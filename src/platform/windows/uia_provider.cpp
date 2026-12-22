#include "uia_provider.h"

#include "../../accessibility/accessibility_tree.h"
#include "win32_backend.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <memory>
#include <nk/platform/window.h>
#include <nk/ui_core/state_flags.h>
#include <optional>
#include <string>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include <wrl/client.h>

// objbase.h defines the `interface` keyword the UI Automation headers use;
// WIN32_LEAN_AND_MEAN strips it out of windows.h.
#include <objbase.h>
#include <uiautomation.h>

namespace nk::detail {

namespace {

using Microsoft::WRL::ComPtr;

/// VARIANT with RAII clearing, so GetPropertyValue never leaks on early return.
class UniqueVariant {
public:
    UniqueVariant() { VariantInit(&value); }

    ~UniqueVariant() { VariantClear(&value); }

    UniqueVariant(const UniqueVariant&) = delete;
    UniqueVariant& operator=(const UniqueVariant&) = delete;

    [[nodiscard]] VARIANT* get() { return &value; }

    /// Transfer ownership of the payload into `out` without copying.
    void release_into(VARIANT* out) {
        *out = value;
        value.vt = VT_EMPTY;
    }

private:
    VARIANT value{};
};

void set_bstr(VARIANT* variant, const std::wstring& text) {
    variant->vt = VT_BSTR;
    variant->bstrVal = SysAllocStringLen(text.c_str(), static_cast<UINT>(text.size()));
}

void set_bool(VARIANT* variant, BOOL value) {
    variant->vt = VT_BOOL;
    variant->boolVal = value != FALSE ? VARIANT_TRUE : VARIANT_FALSE;
}

void set_i4(VARIANT* variant, int value) {
    variant->vt = VT_I4;
    variant->lVal = value;
}

/// SAFEARRAY with four doubles (left, top, width, height).
SAFEARRAY* rect_safearray(const UiaRect& rect) {
    SAFEARRAYBOUND bound{};
    bound.lLbound = 0;
    bound.cElements = 4;
    SAFEARRAY* array = SafeArrayCreate(VT_R8, 1, &bound);
    if (array == nullptr) {
        return nullptr;
    }
    const double values[4] = {rect.left, rect.top, rect.width, rect.height};
    for (LONG index = 0; index < 4; ++index) {
        double element = values[index];
        if (FAILED(SafeArrayPutElement(array, &index, &element))) {
            SafeArrayDestroy(array);
            return nullptr;
        }
    }
    return array;
}

/// UTF-8 copy of a BSTR.
[[nodiscard]] std::string win32_utf8_from_bstr(BSTR text) {
    if (text == nullptr) {
        return {};
    }
    const int length = static_cast<int>(SysStringLen(text));
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr);
    std::string utf8(static_cast<std::size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, length, utf8.data(), bytes, nullptr, nullptr);
    return utf8;
}

/// Numeric prefix of an accessible value string ("42", "37%"), if any.
[[nodiscard]] std::optional<double> parse_accessible_number(std::string_view text) {
    if (text.empty()) {
        return std::nullopt;
    }
    double value = 0.0;
    const auto [pointer, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || pointer == text.data()) {
        return std::nullopt;
    }
    return value;
}

[[nodiscard]] bool has_action(const AccessibleNodeInfo& info, AccessibleAction action) {
    return std::ranges::find(info.actions, action) != info.actions.end();
}

[[nodiscard]] bool is_toggle_role(AccessibleRole role) {
    return role == AccessibleRole::CheckBox || role == AccessibleRole::RadioButton ||
           role == AccessibleRole::ToggleButton;
}

/// Containers whose children are selectable through the shared model's
/// Selected state (lists, tab strips, menus, trees, grids).
[[nodiscard]] bool is_selection_container(AccessibleRole role) {
    return role == AccessibleRole::List || role == AccessibleRole::TabList ||
           role == AccessibleRole::Menu || role == AccessibleRole::Tree ||
           role == AccessibleRole::Grid;
}

/// Items that report Selected state and select through activation.
[[nodiscard]] bool is_selection_item(AccessibleRole role) {
    return role == AccessibleRole::ListItem || role == AccessibleRole::Tab ||
           role == AccessibleRole::TreeItem || role == AccessibleRole::GridCell;
}

/// Widget type-name match accepting both bare and namespaced class names
/// (the tree reports e.g. "nk::ComboBox"), like the AT-SPI mapper's helper.
[[nodiscard]] bool type_is(const AccessibleNodeInfo& info, std::string_view type) {
    return info.type_name == type || info.type_name.ends_with("::" + std::string(type));
}

ToggleState toggle_state(StateFlags state) {
    if (has_flag(state, StateFlags::Mixed)) {
        return ToggleState_Indeterminate;
    }
    return has_flag(state, StateFlags::Checked) ? ToggleState_On : ToggleState_Off;
}

class UiaFragment;

/// Liveness token shared by the bridge, the fragments, and the pattern
/// adapters: clients can hold pattern interfaces past window teardown, so
/// every object that dereferences the site checks the token first and answers
/// UIA_E_ELEMENTNOTAVAILABLE once the bridge disconnected.
using UiaLiveness = std::shared_ptr<std::atomic<bool>>;

/// Last-reported per-element state, diffed on each synchronization to raise
/// property-changed events for what actually moved.
struct UiaReportedState {
    std::string name;
    std::string value;
    ToggleState checked = ToggleState_Off;
    bool selected = false;
    bool enabled = true;
    bool has_numeric_range = false;
};

/// Shared hub every provider reads: the live accessibility tree for one
/// window, its HWND, the lazily created element providers, and the fragment
/// root. Owned by Win32UiaBridge::Impl; providers hold a raw pointer plus the
/// liveness token and are all disconnected before the hub is destroyed.
struct UiaSite {
    HWND hwnd = nullptr;
    Window* window = nullptr;
    std::unique_ptr<AccessibilityTree> tree;
    ComPtr<IRawElementProviderFragmentRoot> root;
    /// The same root object viewed as its simple interface, for the event
    /// raising helpers (cross-interface COM pointers do not convert).
    ComPtr<IRawElementProviderSimple> root_simple;
    std::unordered_map<AccessibleId, void*> providers;
    std::unordered_map<AccessibleId, UiaReportedState> reported;
    UiaLiveness alive = std::make_shared<std::atomic<bool>>(true);
    /// False until the first synchronization walked the tree; the initial
    /// population must not raise structure events.
    bool initial_population_done = false;
    bool clients_connected = false;

    /// Provider for an exposed element, created on first use. The site keeps
    /// the owning reference; UIA adds its own while clients hold the element.
    /// fragment_for returns the simple interface (patterns, event raising);
    /// fragment_navigator_for returns the fragment interface (Navigate,
    /// GetFocus). COM interface pointers do not convert across interfaces, so
    /// callers pick the view they need.
    [[nodiscard]] IRawElementProviderSimple* fragment_for(AccessibleId id);
    [[nodiscard]] IRawElementProviderFragment* fragment_navigator_for(AccessibleId id);

    /// Convert a window-logical rect into physical screen coordinates.
    [[nodiscard]] UiaRect screen_rect(Rect logical) const {
        POINT origin{0, 0};
        ClientToScreen(hwnd, &origin);
        const float scale = win32_dpi_scale_for_hwnd(hwnd);
        return {
            static_cast<double>(origin.x) + static_cast<double>(logical.x * scale),
            static_cast<double>(origin.y) + static_cast<double>(logical.y * scale),
            static_cast<double>(logical.width * scale),
            static_cast<double>(logical.height * scale),
        };
    }

    /// Convert a physical screen point into window-logical coordinates.
    [[nodiscard]] Point logical_point(double x, double y) const {
        POINT origin{0, 0};
        ClientToScreen(hwnd, &origin);
        const float scale = win32_dpi_scale_for_hwnd(hwnd);
        const float inverse = scale > 0.0F ? 1.0F / scale : 1.0F;
        return {
            static_cast<float>(x - origin.x) * inverse,
            static_cast<float>(y - origin.y) * inverse,
        };
    }
};

/// Provider for the first exposed element matching a debug name (relation
/// targets); defined below the fragment class.
[[nodiscard]] IRawElementProviderSimple* find_exposed_by_debug_name(UiaSite& site,
                                                                    std::string_view name);

// --- Pattern adapters --------------------------------------------------------
// IValueProvider and IRangeValueProvider both declare get_IsReadOnly(BOOL*),
// so they cannot be implemented on one C++ class; every pattern is a separate
// stateless adapter object. Each hand-rolls IUnknown like the rest of the
// backend's COM objects (no shared base: that would diamond through IUnknown).

/// Everything a pattern adapter needs: the site, the element id, and the
/// liveness token guarding against post-teardown calls.
struct UiaPatternState {
    UiaSite* site = nullptr;
    AccessibleId id = 0;
    UiaLiveness alive;

    [[nodiscard]] bool live() const { return alive->load(); }
};

class UiaInvokePattern final : public IInvokeProvider {
public:
    UiaInvokePattern(UiaSite* site, AccessibleId id, const UiaLiveness& alive)
        : state_{site, id, alive} {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == IID_IInvokeProvider) {
            *out = static_cast<IInvokeProvider*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_count_; }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = --ref_count_;
        if (count == 0) {
            delete this;
        }
        return count;
    }

    HRESULT STDMETHODCALLTYPE Invoke() override {
        if (!state_.live() || !state_.site->tree->is_exposed(state_.id)) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        const bool performed = state_.site->tree->perform(state_.id, AccessibleAction::Activate) ||
                               state_.site->tree->perform(state_.id, AccessibleAction::Toggle);
        if (performed && UiaClientsAreListening() != FALSE) {
            UiaRaiseAutomationEvent(state_.site->fragment_for(state_.id),
                                    UIA_Invoke_InvokedEventId);
        }
        return performed ? S_OK : UIA_E_INVALIDOPERATION;
    }

private:
    std::atomic<ULONG> ref_count_{1};
    UiaPatternState state_;
};

class UiaTogglePattern final : public IToggleProvider {
public:
    UiaTogglePattern(UiaSite* site, AccessibleId id, const UiaLiveness& alive)
        : state_{site, id, alive} {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == IID_IToggleProvider) {
            *out = static_cast<IToggleProvider*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_count_; }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = --ref_count_;
        if (count == 0) {
            delete this;
        }
        return count;
    }

    HRESULT STDMETHODCALLTYPE get_ToggleState(ToggleState* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        const auto info = state_.site->tree->info(state_.id);
        if (!state_.live() || !info.has_value()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        *out = toggle_state(info->state);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Toggle() override {
        if (!state_.live() || !state_.site->tree->is_exposed(state_.id)) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        const bool performed = state_.site->tree->perform(state_.id, AccessibleAction::Toggle) ||
                               state_.site->tree->perform(state_.id, AccessibleAction::Activate);
        return performed ? S_OK : UIA_E_INVALIDOPERATION;
    }

private:
    std::atomic<ULONG> ref_count_{1};
    UiaPatternState state_;
};

class UiaValuePattern final : public IValueProvider {
public:
    UiaValuePattern(UiaSite* site, AccessibleId id, const UiaLiveness& alive)
        : state_{site, id, alive} {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == IID_IValueProvider) {
            *out = static_cast<IValueProvider*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_count_; }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = --ref_count_;
        if (count == 0) {
            delete this;
        }
        return count;
    }

    HRESULT STDMETHODCALLTYPE get_Value(BSTR* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        const auto info = state_.site->tree->info(state_.id);
        if (!state_.live() || !info.has_value()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        const auto wide = win32_wide_from_utf8(info->value);
        *out = SysAllocStringLen(wide.c_str(), static_cast<UINT>(wide.size()));
        return *out != nullptr ? S_OK : E_OUTOFMEMORY;
    }

    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        // Read-only: the model exposes values, not value setters.
        *out = TRUE;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR /*value*/) override {
        return state_.live() ? UIA_E_INVALIDOPERATION : UIA_E_ELEMENTNOTAVAILABLE;
    }

private:
    std::atomic<ULONG> ref_count_{1};
    UiaPatternState state_;
};

class UiaRangeValuePattern final : public IRangeValueProvider {
public:
    UiaRangeValuePattern(UiaSite* site, AccessibleId id, const UiaLiveness& alive)
        : state_{site, id, alive} {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == IID_IRangeValueProvider) {
            *out = static_cast<IRangeValueProvider*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_count_; }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = --ref_count_;
        if (count == 0) {
            delete this;
        }
        return count;
    }

    HRESULT STDMETHODCALLTYPE get_Value(double* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        const auto info = state_.site->tree->info(state_.id);
        if (!state_.live() || !info.has_value() || !info->numeric_range.has_value()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        const auto& range = *info->numeric_range;
        *out = std::clamp(parse_accessible_number(info->value).value_or(range.minimum),
                          range.minimum,
                          range.maximum);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        const auto info = state_.site->tree->info(state_.id);
        if (!state_.live() || !info.has_value()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        // Read-only indicators (progress, meters) install no setter.
        *out = info->numeric_settable ? FALSE : TRUE;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_Maximum(double* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        const auto info = state_.site->tree->info(state_.id);
        if (!state_.live() || !info.has_value() || !info->numeric_range.has_value()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        *out = info->numeric_range->maximum;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_Minimum(double* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        const auto info = state_.site->tree->info(state_.id);
        if (!state_.live() || !info.has_value() || !info->numeric_range.has_value()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        *out = info->numeric_range->minimum;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_LargeChange(double* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = 0.0; // UIA has no required large-change contract here
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_SmallChange(double* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        const auto info = state_.site->tree->info(state_.id);
        if (!state_.live() || !info.has_value() || !info->numeric_range.has_value()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        *out = info->numeric_range->step;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetValue(double value) override {
        if (!state_.live()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        const bool changed = state_.site->tree->set_numeric_value(state_.id, value);
        return changed ? S_OK : UIA_E_INVALIDOPERATION;
    }

private:
    std::atomic<ULONG> ref_count_{1};
    UiaPatternState state_;
};

class UiaSelectionPattern final : public ISelectionProvider {
public:
    UiaSelectionPattern(UiaSite* site, AccessibleId id, const UiaLiveness& alive)
        : state_{site, id, alive} {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == IID_ISelectionProvider) {
            *out = static_cast<ISelectionProvider*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_count_; }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = --ref_count_;
        if (count == 0) {
            delete this;
        }
        return count;
    }

    // The toolkit's list/tab/menu containers are single-select today.
    HRESULT STDMETHODCALLTYPE get_CanSelectMultiple(BOOL* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = FALSE;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_IsSelectionRequired(BOOL* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = FALSE;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetSelection(SAFEARRAY** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = nullptr;
        if (!state_.live()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        std::vector<IRawElementProviderSimple*> selected;
        for (const auto child : state_.site->tree->children(state_.id)) {
            const auto info = state_.site->tree->info(child);
            if (info.has_value() && (info->state & StateFlags::Selected) != StateFlags::None) {
                selected.push_back(state_.site->fragment_for(child));
            }
        }
        SAFEARRAYBOUND bound{};
        bound.lLbound = 0;
        bound.cElements = static_cast<ULONG>(selected.size());
        *out = SafeArrayCreate(VT_UNKNOWN, 1, &bound);
        if (*out == nullptr) {
            return E_OUTOFMEMORY;
        }
        for (LONG index = 0; index < static_cast<LONG>(selected.size()); ++index) {
            // The array owns one reference; fragment_for's initial reference
            // belongs to the site.
            selected[static_cast<std::size_t>(index)]->AddRef();
            const auto element = selected[static_cast<std::size_t>(index)];
            if (FAILED(SafeArrayPutElement(*out, &index, element))) {
                element->Release();
                SafeArrayDestroy(*out);
                *out = nullptr;
                return E_FAIL;
            }
        }
        return S_OK;
    }

private:
    std::atomic<ULONG> ref_count_{1};
    UiaPatternState state_;
};

class UiaSelectionItemPattern final : public ISelectionItemProvider {
public:
    UiaSelectionItemPattern(UiaSite* site, AccessibleId id, const UiaLiveness& alive)
        : state_{site, id, alive} {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == IID_ISelectionItemProvider) {
            *out = static_cast<ISelectionItemProvider*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_count_; }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = --ref_count_;
        if (count == 0) {
            delete this;
        }
        return count;
    }

    HRESULT STDMETHODCALLTYPE get_IsSelected(BOOL* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        const auto info = state_.site->tree->info(state_.id);
        if (!state_.live() || !info.has_value()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        *out = (info->state & StateFlags::Selected) != StateFlags::None ? TRUE : FALSE;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_SelectionContainer(IRawElementProviderSimple** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = nullptr;
        if (!state_.live()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        const auto parent = state_.site->tree->parent(state_.id);
        if (parent.has_value()) {
            *out = state_.site->fragment_for(*parent);
        } else {
            *out = state_.site->root_simple.Get();
        }
        (*out)->AddRef();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Select() override {
        if (!state_.live() || !state_.site->tree->is_exposed(state_.id)) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        // Activation selects for the toolkit's list items and tabs.
        const bool performed = state_.site->tree->perform(state_.id, AccessibleAction::Activate) ||
                               state_.site->tree->perform(state_.id, AccessibleAction::Toggle);
        if (performed && UiaClientsAreListening() != FALSE) {
            UiaRaiseAutomationEvent(state_.site->fragment_for(state_.id),
                                    UIA_SelectionItem_ElementSelectedEventId);
        }
        return performed ? S_OK : UIA_E_INVALIDOPERATION;
    }

    HRESULT STDMETHODCALLTYPE AddToSelection() override {
        return state_.live() ? E_NOTIMPL : UIA_E_ELEMENTNOTAVAILABLE; // single-select
    }

    HRESULT STDMETHODCALLTYPE RemoveFromSelection() override {
        return state_.live() ? E_NOTIMPL : UIA_E_ELEMENTNOTAVAILABLE;
    }

private:
    std::atomic<ULONG> ref_count_{1};
    UiaPatternState state_;
};

class UiaExpandCollapsePattern final : public IExpandCollapseProvider {
public:
    UiaExpandCollapsePattern(UiaSite* site, AccessibleId id, const UiaLiveness& alive)
        : state_{site, id, alive} {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == IID_IExpandCollapseProvider) {
            *out = static_cast<IExpandCollapseProvider*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_count_; }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = --ref_count_;
        if (count == 0) {
            delete this;
        }
        return count;
    }

    // Children are exposed only while a combo box or submenu is open, so
    // their presence is the expansion state.
    HRESULT STDMETHODCALLTYPE get_ExpandCollapseState(ExpandCollapseState* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        if (!state_.live()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        *out = state_.site->tree->children(state_.id).empty() ? ExpandCollapseState_Collapsed
                                                              : ExpandCollapseState_Expanded;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Expand() override {
        if (!state_.live()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        if (!state_.site->tree->children(state_.id).empty()) {
            return S_OK; // already expanded
        }
        const bool performed = state_.site->tree->perform(state_.id, AccessibleAction::Activate);
        return performed ? S_OK : UIA_E_INVALIDOPERATION;
    }

    HRESULT STDMETHODCALLTYPE Collapse() override {
        if (!state_.live()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        if (state_.site->tree->children(state_.id).empty()) {
            return S_OK; // already collapsed
        }
        // Activation toggles the popup/submenu closed again.
        const bool performed = state_.site->tree->perform(state_.id, AccessibleAction::Activate);
        return performed ? S_OK : UIA_E_INVALIDOPERATION;
    }

private:
    std::atomic<ULONG> ref_count_{1};
    UiaPatternState state_;
};

class UiaScrollItemPattern final : public IScrollItemProvider {
public:
    UiaScrollItemPattern(UiaSite* site, AccessibleId id, const UiaLiveness& alive)
        : state_{site, id, alive} {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == IID_IScrollItemProvider) {
            *out = static_cast<IScrollItemProvider*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_count_; }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = --ref_count_;
        if (count == 0) {
            delete this;
        }
        return count;
    }

    HRESULT STDMETHODCALLTYPE ScrollIntoView() override {
        if (!state_.live() || !state_.site->tree->is_exposed(state_.id)) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        // Scrolls every enclosing ScrollArea inside-out without moving focus.
        const bool revealed = state_.site->tree->reveal(state_.id);
        return revealed ? S_OK : UIA_E_INVALIDOPERATION;
    }

private:
    std::atomic<ULONG> ref_count_{1};
    UiaPatternState state_;
};

// --- Text pattern -------------------------------------------------------------
// Ranges address the element's live committed text (info->value, UTF-8) by
// BYTE offset, clamped on every use so a stale range never reads out of
// bounds. Movement counts code points, matching how the AT-SPI bridge counts
// characters.

class UiaTextRange;

/// Byte offset of the n-th code point (n may equal the code point count).
[[nodiscard]] std::size_t utf8_byte_offset_for_index(std::string_view text, std::size_t index) {
    std::size_t seen = 0;
    std::size_t byte = 0;
    while (byte < text.size() && seen < index) {
        const auto lead = static_cast<unsigned char>(text[byte]);
        std::size_t length = 1;
        if ((lead & 0x80U) == 0x00U) {
            length = 1;
        } else if ((lead & 0xE0U) == 0xC0U) {
            length = 2;
        } else if ((lead & 0xF0U) == 0xE0U) {
            length = 3;
        } else if ((lead & 0xF8U) == 0xF0U) {
            length = 4;
        }
        byte += length;
        ++seen;
    }
    return byte;
}

/// Code point index for a byte offset (clamped into the text).
[[nodiscard]] std::size_t utf8_index_for_byte_offset(std::string_view text, std::size_t byte) {
    byte = std::min(byte, text.size());
    std::size_t seen = 0;
    std::size_t at = 0;
    while (at < byte) {
        const auto lead = static_cast<unsigned char>(text[at]);
        std::size_t length = 1;
        if ((lead & 0x80U) == 0x00U) {
            length = 1;
        } else if ((lead & 0xE0U) == 0xC0U) {
            length = 2;
        } else if ((lead & 0xF0U) == 0xE0U) {
            length = 3;
        } else if ((lead & 0xF8U) == 0xF0U) {
            length = 4;
        }
        at += length;
        ++seen;
    }
    return seen;
}

[[nodiscard]] std::size_t clamp_text_offset(std::string_view text, std::size_t offset) {
    return std::min(offset, text.size());
}

/// Byte bounds [start, end) of the unit enclosing `offset`.
void unit_bounds(std::string_view text,
                 TextUnit unit,
                 std::size_t offset,
                 std::size_t& start,
                 std::size_t& end) {
    offset = clamp_text_offset(text, offset);
    switch (unit) {
    case TextUnit_Character: {
        // The unit containing offset is the code point AT offset (or, at the
        // very end, the degenerate end).
        std::size_t index = utf8_index_for_byte_offset(text, offset);
        start = utf8_byte_offset_for_index(text, index);
        end = utf8_byte_offset_for_index(text, index + 1);
        return;
    }
    case TextUnit_Word: {
        const auto is_space = [](char c) {
            return c == ' ' || c == '\t' || c == '\n' || c == '\r';
        };
        // A position inside a word resolves to that word; a position on
        // whitespace resolves to the word before it (the classic caret-on-
        // the-space boundary rule).
        start = offset;
        if (start < text.size() && !is_space(text[start])) {
            while (start > 0 && !is_space(text[start - 1])) {
                --start;
            }
        } else {
            while (start > 0 && is_space(text[start - 1])) {
                --start;
            }
            while (start > 0 && !is_space(text[start - 1])) {
                --start;
            }
        }
        end = offset;
        while (end < text.size() && is_space(text[end])) {
            ++end;
        }
        while (end < text.size() && !is_space(text[end])) {
            ++end;
        }
        return;
    }
    case TextUnit_Line:
    case TextUnit_Paragraph: {
        start = offset;
        while (start > 0 && text[start - 1] != '\n') {
            --start;
        }
        end = offset;
        while (end < text.size() && text[end] != '\n') {
            ++end;
        }
        if (unit == TextUnit_Line && end < text.size()) {
            ++end; // the newline belongs to the line
        }
        return;
    }
    case TextUnit_Document:
    case TextUnit_Format:
    default: {
        start = 0;
        end = text.size();
        return;
    }
    }
}

/// Signed code point delta between two byte offsets.
[[nodiscard]] long codepoint_delta(std::string_view text, std::size_t from, std::size_t to) {
    from = clamp_text_offset(text, from);
    to = clamp_text_offset(text, to);
    if (from == to) {
        return 0;
    }
    const auto from_index = utf8_index_for_byte_offset(text, from);
    const auto to_index = utf8_index_for_byte_offset(text, to);
    return static_cast<long>(to_index) - static_cast<long>(from_index);
}

/// A live text range over one element; offsets are byte-based and re-clamped
/// against the current text on every call.
class UiaTextRange final : public ITextRangeProvider {
public:
    UiaTextRange(UiaSite* site,
                 AccessibleId id,
                 const UiaLiveness& alive,
                 std::size_t start,
                 std::size_t end)
        : site_(site), id_(id), alive_(alive), start_(start), end_(end) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == IID_ITextRangeProvider) {
            *out = static_cast<ITextRangeProvider*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_count_; }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = --ref_count_;
        if (count == 0) {
            delete this;
        }
        return count;
    }

    // ITextRangeProvider
    HRESULT STDMETHODCALLTYPE Clone(ITextRangeProvider** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = new UiaTextRange(site_, id_, alive_, start_, end_);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Compare(ITextRangeProvider* range, BOOL* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = FALSE;
        const auto same = same_element_range(range);
        if (same.has_value()) {
            const auto text = current_text();
            *out = same->first == start_ && same->second == end_ ? TRUE : FALSE;
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE CompareEndpoints(TextPatternRangeEndpoint endpoint,
                                               ITextRangeProvider* range,
                                               TextPatternRangeEndpoint target_endpoint,
                                               int* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = 0;
        const auto same = same_element_range(range);
        if (!same.has_value()) {
            return E_INVALIDARG;
        }
        const auto text = current_text();
        const std::size_t mine = endpoint == TextPatternRangeEndpoint_Start ? start_ : end_;
        const std::size_t theirs =
            target_endpoint == TextPatternRangeEndpoint_Start ? same->first : same->second;
        *out = static_cast<int>(codepoint_delta(text, theirs, mine));
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE ExpandToEnclosingUnit(TextUnit unit) override {
        if (!alive()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        const auto text = current_text();
        unit_bounds(text, unit, start_, start_, end_);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE FindAttribute(TEXTATTRIBUTEID /*attribute*/,
                                            VARIANT /*value*/,
                                            BOOL /*backward*/,
                                            ITextRangeProvider** /*out*/) override {
        return UIA_E_NOTSUPPORTED; // no attributes are exposed
    }

    HRESULT STDMETHODCALLTYPE FindText(BSTR text,
                                       BOOL /*backward*/,
                                       BOOL ignore_case,
                                       ITextRangeProvider** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = nullptr;
        const auto current = current_text();
        const auto needle = win32_utf8_from_bstr(text);
        if (needle.empty()) {
            return S_FALSE;
        }
        std::size_t found = std::string::npos;
        if (ignore_case != FALSE) {
            const auto lower = [](std::string s) {
                for (char& c : s) {
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                }
                return s;
            };
            const auto haystack = lower(current.substr(start_, end_ - start_));
            const auto match = haystack.find(lower(needle));
            if (match != std::string::npos) {
                found = start_ + match;
            }
        } else {
            found = current.find(needle, start_);
            if (found >= end_) {
                found = std::string::npos;
            }
        }
        if (found == std::string::npos) {
            return S_FALSE;
        }
        *out = new UiaTextRange(site_, id_, alive_, found, found + needle.size());
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetAttributeValue(TEXTATTRIBUTEID /*attribute*/,
                                                VARIANT* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        VariantInit(out);
        return UIA_E_NOTSUPPORTED; // no attributes are exposed
    }

    HRESULT STDMETHODCALLTYPE GetBoundingRectangles(SAFEARRAY** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = nullptr;
        const auto info = current_info();
        if (!info.has_value()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        // Line-level geometry is not in the shared model; the element rect
        // stands in for the whole range.
        *out = rect_safearray(site_->screen_rect(info->bounds));
        return *out != nullptr ? S_OK : E_OUTOFMEMORY;
    }

    HRESULT STDMETHODCALLTYPE GetEnclosingElement(IRawElementProviderSimple** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        if (!alive()) {
            *out = nullptr;
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        *out = site_->fragment_for(id_);
        (*out)->AddRef();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetText(int max_length, BSTR* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        const auto text = current_text();
        auto start = clamp_text_offset(text, start_);
        auto end = clamp_text_offset(text, end_);
        if (start > end) {
            std::swap(start, end);
        }
        std::string_view range_text = std::string_view(text).substr(start, end - start);
        if (max_length >= 0) {
            const auto limit =
                utf8_byte_offset_for_index(range_text, static_cast<std::size_t>(max_length));
            range_text = range_text.substr(0, limit);
        }
        const auto wide = win32_wide_from_utf8(range_text);
        *out = SysAllocStringLen(wide.c_str(), static_cast<UINT>(wide.size()));
        return *out != nullptr ? S_OK : E_OUTOFMEMORY;
    }

    HRESULT STDMETHODCALLTYPE Move(TextUnit unit, int count, int* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = 0;
        if (count == 0) {
            return S_OK;
        }
        const auto text = current_text();
        const auto is_space = [](char c) {
            return c == ' ' || c == '\t' || c == '\n' || c == '\r';
        };
        long moved = 0;
        std::size_t position = start_;
        const int direction = count > 0 ? 1 : -1;
        for (int i = 0; i < count * direction; ++i) {
            std::size_t next_start = 0;
            std::size_t next_end = 0;
            unit_bounds(text, unit, position, next_start, next_end);
            std::size_t next = direction > 0 ? next_end : next_start;
            if (direction > 0 && unit == TextUnit_Word) {
                // Collapse at the START of the next word, past the trailing
                // space, so a following ExpandToEnclosingUnit yields it.
                while (next < text.size() && is_space(text[next])) {
                    ++next;
                }
            }
            if (direction < 0) {
                // Moving backwards lands at the start of the enclosing unit;
                // step past it into the previous unit.
                if (next == position) {
                    unit_bounds(text, unit, position - 1, next_start, next_end);
                    next = next_start;
                }
                if (next == position) {
                    break; // at the document start already
                }
            } else if (next == position) {
                // Degenerate unit at the end of the text: done.
                break;
            }
            position = next;
            moved += direction;
        }
        start_ = clamp_text_offset(text, position);
        end_ = start_; // Move collapses to a degenerate range
        *out = static_cast<int>(moved);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE MoveEndpointByUnit(TextPatternRangeEndpoint endpoint,
                                                 TextUnit unit,
                                                 int count,
                                                 int* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = 0;
        if (count == 0) {
            return S_OK;
        }
        const auto text = current_text();
        std::size_t& offset = endpoint == TextPatternRangeEndpoint_Start ? start_ : end_;
        long moved = 0;
        const int direction = count > 0 ? 1 : -1;
        for (int i = 0; i < count * direction; ++i) {
            std::size_t unit_start = 0;
            std::size_t unit_end = 0;
            unit_bounds(text, unit, offset, unit_start, unit_end);
            std::size_t next = direction > 0 ? unit_end : unit_start;
            if (direction < 0 && next == offset) {
                unit_bounds(text, unit, offset - 1, unit_start, unit_end);
                next = unit_start;
            }
            if (next == offset) {
                break;
            }
            offset = next;
            moved += direction;
        }
        *out = static_cast<int>(moved);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE
    MoveEndpointByRange(TextPatternRangeEndpoint endpoint,
                        ITextRangeProvider* range,
                        TextPatternRangeEndpoint target_endpoint) override {
        const auto same = same_element_range(range);
        if (!same.has_value()) {
            return E_INVALIDARG;
        }
        const std::size_t target =
            target_endpoint == TextPatternRangeEndpoint_Start ? same->first : same->second;
        if (endpoint == TextPatternRangeEndpoint_Start) {
            start_ = target;
        } else {
            end_ = target;
        }
        normalize();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Select() override {
        // The shared accessibility model exposes editor text read-only;
        // setting the selection through the tree needs a model extension.
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE AddToSelection() override {
        return E_NOTIMPL; // single selection only
    }

    HRESULT STDMETHODCALLTYPE RemoveFromSelection() override {
        return E_NOTIMPL; // single selection only
    }

    HRESULT STDMETHODCALLTYPE ScrollIntoView(BOOL /*align_to_top*/) override {
        if (!alive() || !site_->tree->is_exposed(id_)) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        (void)site_->tree->reveal(id_);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetChildren(SAFEARRAY** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        // The text of an element has no child elements.
        *out = nullptr;
        return S_OK;
    }

private:
    [[nodiscard]] bool alive() const { return alive_->load(); }

    [[nodiscard]] std::string current_text() const {
        const auto info = site_->tree->info(id_);
        return info.has_value() ? info->value : std::string{};
    }

    [[nodiscard]] std::optional<AccessibleNodeInfo> current_info() const {
        return site_->tree->info(id_);
    }

    /// Offsets of another range's endpoints when it addresses the same live
    /// element, re-clamped against the current text.
    [[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>>
    same_element_range(ITextRangeProvider* range) const {
        if (range == nullptr) {
            return std::nullopt;
        }
        auto* other = dynamic_cast<UiaTextRange*>(range);
        if (other == nullptr || !other->alive() || !alive() || other->id_ != id_) {
            return std::nullopt;
        }
        const auto text = current_text();
        return std::make_pair(clamp_text_offset(text, other->start_),
                              clamp_text_offset(text, other->end_));
    }

    void normalize() {
        if (start_ > end_) {
            std::swap(start_, end_);
        }
    }

    std::atomic<ULONG> ref_count_{1};
    UiaSite* site_;
    AccessibleId id_;
    UiaLiveness alive_;
    std::size_t start_;
    std::size_t end_;
};

class UiaTextPattern final : public ITextProvider {
public:
    UiaTextPattern(UiaSite* site, AccessibleId id, const UiaLiveness& alive)
        : state_{site, id, alive} {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == IID_ITextProvider) {
            *out = static_cast<ITextProvider*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_count_; }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = --ref_count_;
        if (count == 0) {
            delete this;
        }
        return count;
    }

    // ITextProvider
    HRESULT STDMETHODCALLTYPE GetSelection(SAFEARRAY** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = nullptr;
        const auto info = state_.site->tree->info(state_.id);
        if (!state_.live() || !info.has_value() || !info->text_cursor.has_value()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        // The editor selection is cursor..anchor (single selection).
        const std::size_t cursor = *info->text_cursor;
        const std::size_t anchor = info->text_anchor.has_value() ? *info->text_anchor : cursor;
        return single_range_array(out, std::min(cursor, anchor), std::max(cursor, anchor));
    }

    HRESULT STDMETHODCALLTYPE GetVisibleRanges(SAFEARRAY** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        // Viewport geometry is not in the shared model; the document stands
        // in as the single visible range.
        const auto text = current_text();
        return single_range_array(out, 0, text.size());
    }

    HRESULT STDMETHODCALLTYPE RangeFromChild(IRawElementProviderSimple* /*child*/,
                                             ITextRangeProvider** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        const auto text = current_text();
        *out = new UiaTextRange(state_.site, state_.id, state_.alive, 0, text.size());
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE RangeFromPoint(UiaPoint /*point*/,
                                             ITextRangeProvider** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        // Per-glyph hit geometry is not in the shared model; the collapsed
        // document-start range is the honest floor.
        *out = new UiaTextRange(state_.site, state_.id, state_.alive, 0, 0);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_DocumentRange(ITextRangeProvider** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        const auto text = current_text();
        *out = new UiaTextRange(state_.site, state_.id, state_.alive, 0, text.size());
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_SupportedTextSelection(SupportedTextSelection* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = SupportedTextSelection_Single;
        return S_OK;
    }

private:
    [[nodiscard]] std::string current_text() const {
        const auto info = state_.site->tree->info(state_.id);
        return info.has_value() ? info->value : std::string{};
    }

    HRESULT single_range_array(SAFEARRAY** out, std::size_t start, std::size_t end) {
        auto* range = new UiaTextRange(state_.site, state_.id, state_.alive, start, end);
        SAFEARRAYBOUND bound{};
        bound.lLbound = 0;
        bound.cElements = 1;
        *out = SafeArrayCreate(VT_UNKNOWN, 1, &bound);
        if (*out == nullptr) {
            range->Release();
            return E_OUTOFMEMORY;
        }
        // The array owns one reference (ours is the initial one).
        const auto unknown = static_cast<IUnknown*>(range);
        if (FAILED(SafeArrayPutElement(*out, &bound.lLbound, unknown))) {
            range->Release();
            SafeArrayDestroy(*out);
            *out = nullptr;
            return E_FAIL;
        }
        return S_OK;
    }

    std::atomic<ULONG> ref_count_{1};
    UiaPatternState state_;
};

// --- Element provider --------------------------------------------------------

/// UIA provider for one exposed element. Answers every property live from the
/// accessibility tree; pattern calls run tree actions directly (providers are
/// handed out on the UI-thread STA, so UIA calls back on the UI thread).
class UiaFragment final : public IRawElementProviderSimple, public IRawElementProviderFragment {
public:
    UiaFragment(UiaSite* site, AccessibleId id) : site_(site), id_(id), alive_(site->alive) {}

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == IID_IRawElementProviderSimple) {
            *out = static_cast<IRawElementProviderSimple*>(this);
        } else if (riid == IID_IRawElementProviderFragment) {
            *out = static_cast<IRawElementProviderFragment*>(this);
        } else {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_count_; }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = --ref_count_;
        if (count == 0) {
            delete this;
        }
        return count;
    }

    // IRawElementProviderSimple
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        // Server-side provider with COM-threading support: providers are handed
        // out on the UI-thread STA, so every UIA callback arrives on the UI
        // thread and can touch the widget tree without locks or marshaling.
        *out = ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID pattern, IUnknown** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = nullptr;
        const auto info = site_->tree->info(id_);
        if (!info.has_value()) {
            return S_OK; // destroyed widgets simply expose no patterns
        }
        switch (pattern) {
        case UIA_InvokePatternId:
            if (has_action(*info, AccessibleAction::Activate)) {
                *out = new UiaInvokePattern(site_, id_, alive_);
            }
            break;
        case UIA_TogglePatternId:
            if (has_action(*info, AccessibleAction::Toggle) || is_toggle_role(info->role)) {
                *out = new UiaTogglePattern(site_, id_, alive_);
            }
            break;
        case UIA_ValuePatternId:
            if (!info->value.empty() || info->role == AccessibleRole::TextInput) {
                *out = new UiaValuePattern(site_, id_, alive_);
            }
            break;
        case UIA_RangeValuePatternId:
            if (info->numeric_range.has_value()) {
                *out = new UiaRangeValuePattern(site_, id_, alive_);
            }
            break;
        case UIA_SelectionPatternId:
            if (is_selection_container(info->role)) {
                *out = new UiaSelectionPattern(site_, id_, alive_);
            }
            break;
        case UIA_SelectionItemPatternId:
            if (is_selection_item(info->role)) {
                *out = new UiaSelectionItemPattern(site_, id_, alive_);
            }
            break;
        case UIA_ExpandCollapsePatternId:
            if (type_is(*info, "ComboBox") ||
                (info->role == AccessibleRole::MenuItem && !site_->tree->children(id_).empty())) {
                *out = new UiaExpandCollapsePattern(site_, id_, alive_);
            }
            break;
        case UIA_ScrollItemPatternId:
            // Anything inside a scrollable container can be scrolled into
            // view, not just the classic item roles.
            if (site_->tree->has_scrollable_ancestor(id_)) {
                *out = new UiaScrollItemPattern(site_, id_, alive_);
            }
            break;
        case UIA_TextPatternId:
            // Editors expose their committed text (secure editors already
            // report a masked value through the shared model).
            if (info->role == AccessibleRole::TextInput) {
                *out = new UiaTextPattern(site_, id_, alive_);
            }
            break;
        default:
            break;
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID property, VARIANT* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        UniqueVariant variant;
        const auto info = site_->tree->info(id_);
        if (!info.has_value()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        switch (property) {
        case UIA_NamePropertyId:
            set_bstr(variant.get(), win32_wide_from_utf8(info->name));
            break;
        case UIA_ControlTypePropertyId:
            set_i4(variant.get(), win32_uia_control_type(info->role, info->type_name));
            break;
        case UIA_IsControlElementPropertyId:
            set_bool(variant.get(), TRUE);
            break;
        case UIA_IsContentElementPropertyId:
            // Separators decorate rather than carry content.
            set_bool(variant.get(), info->role == AccessibleRole::Separator ? FALSE : TRUE);
            break;
        case UIA_IsEnabledPropertyId:
            set_bool(variant.get(), info->enabled ? TRUE : FALSE);
            break;
        case UIA_IsKeyboardFocusablePropertyId:
            set_bool(variant.get(), info->focusable ? TRUE : FALSE);
            break;
        case UIA_HasKeyboardFocusPropertyId:
            set_bool(variant.get(), info->focused ? TRUE : FALSE);
            break;
        case UIA_BoundingRectanglePropertyId: {
            const auto rect = rect_safearray(site_->screen_rect(info->bounds));
            if (rect != nullptr) {
                variant.get()->vt = VT_R8 | VT_ARRAY;
                variant.get()->parray = rect;
            }
            break;
        }
        case UIA_AutomationIdPropertyId:
            set_bstr(variant.get(), win32_wide_from_utf8(info->debug_name));
            break;
        case UIA_HelpTextPropertyId:
            set_bstr(variant.get(), win32_wide_from_utf8(info->description));
            break;
        case UIA_FrameworkIdPropertyId:
            set_bstr(variant.get(), L"NodalKit");
            break;
        case UIA_ProviderDescriptionPropertyId:
            set_bstr(variant.get(), L"NodalKit:Win32:UIA");
            break;
        case UIA_NativeWindowHandlePropertyId:
            // Fragments are windowless; only the root has a real HWND.
            set_i4(variant.get(), 0);
            break;
        case UIA_ProcessIdPropertyId:
            set_i4(variant.get(), static_cast<int>(GetCurrentProcessId()));
            break;
        case UIA_IsPasswordPropertyId:
            set_bool(variant.get(), info->secure ? TRUE : FALSE);
            break;
        case UIA_LabeledByPropertyId: {
            // Resolve the first LabelledBy relation target by debug name —
            // the shared model stores relations as debug-name references.
            for (const auto& relation : info->relations) {
                if (relation.kind != AccessibleRelationKind::LabelledBy) {
                    continue;
                }
                if (const auto target =
                        find_exposed_by_debug_name(*site_, relation.target_debug_name)) {
                    variant.get()->vt = VT_UNKNOWN;
                    variant.get()->punkVal = target;
                    break; // VARIANT owns this reference
                }
            }
            break;
        }
        case UIA_LiveSettingPropertyId:
            // Status elements (toasts, status bars) announce politely.
            if (info->role == AccessibleRole::Status) {
                set_i4(variant.get(), static_cast<int>(LiveSetting::Polite));
            }
            break;
        default:
            break; // VT_EMPTY: UIA falls back to its defaults for this element
        }
        variant.release_into(out);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        // Only window-hosted (root) elements have a default host provider.
        *out = nullptr;
        return S_OK;
    }

    // IRawElementProviderFragment
    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection direction,
                                       IRawElementProviderFragment** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = nullptr;
        if (!site_->tree->is_exposed(id_)) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        std::optional<AccessibleId> target;
        switch (direction) {
        case NavigateDirection_Parent: {
            // A nullopt parent means the window root is the parent.
            const auto parent = site_->tree->parent(id_);
            if (parent.has_value()) {
                *out = site_->fragment_navigator_for(*parent);
                (*out)->AddRef();
            } else {
                site_->root.CopyTo(out);
            }
            return S_OK;
        }
        case NavigateDirection_NextSibling:
        case NavigateDirection_PreviousSibling: {
            const auto siblings = sibling_ids();
            const auto found = std::ranges::find(siblings, id_);
            if (found == siblings.end()) {
                return S_OK;
            }
            if (direction == NavigateDirection_NextSibling && std::next(found) != siblings.end()) {
                target = *std::next(found);
            } else if (direction == NavigateDirection_PreviousSibling &&
                       found != siblings.begin()) {
                target = *std::prev(found);
            }
            break;
        }
        case NavigateDirection_FirstChild: {
            const auto children = site_->tree->children(id_);
            if (!children.empty()) {
                target = children.front();
            }
            break;
        }
        case NavigateDirection_LastChild: {
            const auto children = site_->tree->children(id_);
            if (!children.empty()) {
                target = children.back();
            }
            break;
        }
        default:
            return S_OK;
        }
        if (target.has_value()) {
            *out = site_->fragment_navigator_for(*target);
            (*out)->AddRef();
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        // Tree ids are dense per window and never reused, which is exactly the
        // runtime-id suffix contract.
        constexpr LONG kRuntimeIdLength = 2;
        const LONG elements[kRuntimeIdLength] = {UiaAppendRuntimeId, static_cast<LONG>(id_)};
        SAFEARRAYBOUND bound{};
        bound.lLbound = 0;
        bound.cElements = kRuntimeIdLength;
        *out = SafeArrayCreate(VT_I4, 1, &bound);
        if (*out == nullptr) {
            return E_OUTOFMEMORY;
        }
        for (LONG index = 0; index < kRuntimeIdLength; ++index) {
            const LONG element = elements[index];
            if (FAILED(SafeArrayPutElement(*out, &index, const_cast<LONG*>(&element)))) {
                SafeArrayDestroy(*out);
                *out = nullptr;
                return E_FAIL;
            }
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        const auto info = site_->tree->info(id_);
        if (!info.has_value()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        *out = site_->screen_rect(info->bounds);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        // The toolkit hosts no other automation frameworks.
        *out = nullptr;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetFocus() override {
        if (!site_->tree->is_exposed(id_)) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        (void)site_->tree->focus(id_);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        if (site_->root == nullptr) {
            *out = nullptr;
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        site_->root.CopyTo(out);
        return S_OK;
    }

private:
    /// Ids of this element's siblings (parent's children, or the root children
    /// for top-level elements), used to answer sibling navigation.
    [[nodiscard]] std::vector<AccessibleId> sibling_ids() const {
        const auto parent = site_->tree->parent(id_);
        return parent.has_value() ? site_->tree->children(*parent) : site_->tree->root_children();
    }

    std::atomic<ULONG> ref_count_{1};
    UiaSite* site_;
    AccessibleId id_;
    UiaLiveness alive_;
};

// --- Fragment root provider --------------------------------------------------

/// UIA provider for the window itself: the fragment root handed to
/// UiaReturnRawElementProvider. Window-level defaults (name, runtime id,
/// process id, class name, base geometry) are left to the host window provider
/// by returning VT_EMPTY; only the fragment tree is described here. The root
/// also carries the Window pattern.
class UiaRootFragment final : public IRawElementProviderSimple,
                              public IRawElementProviderFragment,
                              public IRawElementProviderFragmentRoot,
                              public IWindowProvider {
public:
    explicit UiaRootFragment(UiaSite* site) : site_(site), alive_(site->alive) {}

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == IID_IRawElementProviderSimple) {
            *out = static_cast<IRawElementProviderSimple*>(this);
        } else if (riid == IID_IRawElementProviderFragment) {
            *out = static_cast<IRawElementProviderFragment*>(this);
        } else if (riid == IID_IRawElementProviderFragmentRoot) {
            *out = static_cast<IRawElementProviderFragmentRoot*>(this);
        } else if (riid == IID_IWindowProvider) {
            *out = static_cast<IWindowProvider*>(this);
        } else {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_count_; }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = --ref_count_;
        if (count == 0) {
            delete this;
        }
        return count;
    }

    // IRawElementProviderSimple
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID pattern, IUnknown** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        if (pattern == UIA_WindowPatternId) {
            *out = static_cast<IWindowProvider*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID property, VARIANT* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        UniqueVariant variant;
        switch (property) {
        case UIA_ControlTypePropertyId:
            set_i4(variant.get(), UIA_WindowControlTypeId);
            break;
        case UIA_IsControlElementPropertyId:
        case UIA_IsContentElementPropertyId:
            set_bool(variant.get(), TRUE);
            break;
        case UIA_FrameworkIdPropertyId:
            set_bstr(variant.get(), L"NodalKit");
            break;
        case UIA_ProviderDescriptionPropertyId:
            set_bstr(variant.get(), L"NodalKit:Win32:UIA");
            break;
        default:
            break; // VT_EMPTY: the host window provider supplies the rest
        }
        variant.release_into(out);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        return UiaHostProviderFromHwnd(site_->hwnd, out);
    }

    // IRawElementProviderFragment
    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection direction,
                                       IRawElementProviderFragment** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = nullptr;
        if (direction == NavigateDirection_FirstChild || direction == NavigateDirection_LastChild) {
            const auto children = site_->tree->root_children();
            if (children.empty()) {
                return S_OK;
            }
            *out = site_->fragment_navigator_for(
                direction == NavigateDirection_FirstChild ? children.front() : children.back());
            (*out)->AddRef();
        }
        // Parent/sibling navigation above the root is the host's job.
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        // The host window provider derives the root runtime id from the HWND.
        *out = nullptr;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        RECT client{};
        GetClientRect(site_->hwnd, &client);
        *out = site_->screen_rect({0.0F,
                                   0.0F,
                                   static_cast<float>(client.right - client.left),
                                   static_cast<float>(client.bottom - client.top)});
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = nullptr;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetFocus() override {
        // UIA focuses the window first; nothing widget-side to do at the root.
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = this;
        AddRef();
        return S_OK;
    }

    // IRawElementProviderFragmentRoot
    HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double x,
                                                       double y,
                                                       IRawElementProviderFragment** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = nullptr;
        const Point logical = site_->logical_point(x, y);
        const auto hit = site_->tree->hit_test(logical);
        if (hit.has_value()) {
            *out = site_->fragment_navigator_for(*hit);
            (*out)->AddRef();
            return S_OK;
        }
        // No child at the point: the root itself receives the input.
        *out = this;
        AddRef();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment** out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = nullptr;
        const auto focused = site_->tree->focused();
        if (focused.has_value()) {
            *out = site_->fragment_navigator_for(*focused);
            (*out)->AddRef();
        }
        return S_OK;
    }

    // IWindowProvider
    HRESULT STDMETHODCALLTYPE get_CanMaximize(BOOL* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        const auto style = GetWindowLongPtrW(site_->hwnd, GWL_STYLE);
        *out = (style & WS_MAXIMIZEBOX) != 0 ? TRUE : FALSE;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_CanMinimize(BOOL* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        const auto style = GetWindowLongPtrW(site_->hwnd, GWL_STYLE);
        *out = (style & WS_MINIMIZEBOX) != 0 ? TRUE : FALSE;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_IsModal(BOOL* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        // The exposure rules surface only the topmost modal dialog while one
        // is shown, so a lone Dialog child means the window is modal.
        const auto children = site_->tree->root_children();
        *out = children.size() == 1 &&
                       site_->tree->info(children.front())->role == AccessibleRole::Dialog
                   ? TRUE
                   : FALSE;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_IsTopmost(BOOL* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = FALSE;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_WindowVisualState(WindowVisualState* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        if (IsZoomed(site_->hwnd) != FALSE) {
            *out = WindowVisualState_Maximized;
        } else if (IsIconic(site_->hwnd) != FALSE) {
            *out = WindowVisualState_Minimized;
        } else {
            *out = WindowVisualState_Normal;
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_WindowInteractionState(WindowInteractionState* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = WindowInteractionState_ReadyForUserInteraction;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetVisualState(WindowVisualState state) override {
        switch (state) {
        case WindowVisualState_Maximized:
            ShowWindow(site_->hwnd, SW_MAXIMIZE);
            return S_OK;
        case WindowVisualState_Minimized:
            ShowWindow(site_->hwnd, SW_MINIMIZE);
            return S_OK;
        case WindowVisualState_Normal:
            ShowWindow(site_->hwnd, SW_RESTORE);
            return S_OK;
        default:
            return E_INVALIDARG;
        }
    }

    HRESULT STDMETHODCALLTYPE Close() override {
        // Route through the toolkit's close handling, exactly like the title
        // bar close button.
        SendMessageW(site_->hwnd, WM_CLOSE, 0, 0);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE WaitForInputIdle(int /*milliseconds*/, BOOL* out) override {
        if (out == nullptr) {
            return E_POINTER;
        }
        *out = FALSE; // the toolkit has no separate input-idle state
        return S_OK;
    }

private:
    std::atomic<ULONG> ref_count_{1};
    UiaSite* site_;
    UiaLiveness alive_;
};

UiaFragment* ensure_fragment(UiaSite& site, AccessibleId id) {
    if (const auto found = site.providers.find(id); found != site.providers.end()) {
        return static_cast<UiaFragment*>(found->second);
    }
    auto* provider = new UiaFragment(&site, id);
    site.providers.emplace(id, provider);
    return provider;
}

/// Provider for the first exposed element whose debug name matches, with an
/// extra reference for the caller (relation properties hand the reference to
/// the receiving VARIANT). Null when nothing matches.
[[nodiscard]] IRawElementProviderSimple* find_exposed_by_debug_name(UiaSite& site,
                                                                    std::string_view name) {
    if (name.empty()) {
        return nullptr; // unnamed targets cannot be resolved
    }
    std::vector<AccessibleId> stack = site.tree->root_children();
    while (!stack.empty()) {
        const auto id = stack.back();
        stack.pop_back();
        const auto info = site.tree->info(id);
        if (info.has_value()) {
            if (info->debug_name == name) {
                auto* provider = site.fragment_for(id);
                provider->AddRef();
                return provider;
            }
            for (const auto child : site.tree->children(id)) {
                stack.push_back(child);
            }
        }
    }
    return nullptr;
}

IRawElementProviderSimple* UiaSite::fragment_for(AccessibleId id) {
    return ensure_fragment(*this, id);
}

IRawElementProviderFragment* UiaSite::fragment_navigator_for(AccessibleId id) {
    return ensure_fragment(*this, id);
}

/// Drop the site's owning reference for an element and disconnect clients.
void retire_fragment(UiaSite& site, AccessibleId id) {
    if (const auto found = site.providers.find(id); found != site.providers.end()) {
        auto* provider = static_cast<UiaFragment*>(found->second);
        site.providers.erase(found);
        UiaDisconnectProvider(provider);
        provider->Release();
    }
    site.reported.erase(id);
}

/// Announce a child appearing/disappearing under its parent (or the root when
/// the parent is gone, which tells clients to rescan). ChildRemoved carries
/// the removed element's runtime id as a raw int pair.
void raise_structure_changed(UiaSite& site, AccessibleId id, StructureChangeType type) {
    IRawElementProviderSimple* target = nullptr;
    const auto parent = site.tree->parent(id);
    if (parent.has_value()) {
        target = site.fragment_for(*parent);
    } else {
        target = site.root_simple.Get();
    }
    if (target == nullptr) {
        return;
    }
    if (type == StructureChangeType_ChildRemoved) {
        int runtime_id[2] = {UiaAppendRuntimeId, static_cast<int>(id)};
        UiaRaiseStructureChangedEvent(target, type, runtime_id, 2);
        return;
    }
    UiaRaiseStructureChangedEvent(target, type, nullptr, 0);
}

void raise_string_property(IRawElementProviderSimple* provider,
                           PROPERTYID property,
                           const std::string& old_value,
                           const std::string& new_value) {
    VARIANT old_variant{};
    VARIANT new_variant{};
    const auto old_wide = win32_wide_from_utf8(old_value);
    const auto new_wide = win32_wide_from_utf8(new_value);
    old_variant.vt = VT_BSTR;
    old_variant.bstrVal = SysAllocStringLen(old_wide.c_str(), static_cast<UINT>(old_wide.size()));
    new_variant.vt = VT_BSTR;
    new_variant.bstrVal = SysAllocStringLen(new_wide.c_str(), static_cast<UINT>(new_wide.size()));
    UiaRaiseAutomationPropertyChangedEvent(provider, property, old_variant, new_variant);
    VariantClear(&old_variant);
    VariantClear(&new_variant);
}

void raise_bool_property(IRawElementProviderSimple* provider,
                         PROPERTYID property,
                         bool old_value,
                         bool new_value) {
    VARIANT old_variant{};
    VARIANT new_variant{};
    old_variant.vt = VT_BOOL;
    old_variant.boolVal = old_value ? VARIANT_TRUE : VARIANT_FALSE;
    new_variant.vt = VT_BOOL;
    new_variant.boolVal = new_value ? VARIANT_TRUE : VARIANT_FALSE;
    UiaRaiseAutomationPropertyChangedEvent(provider, property, old_variant, new_variant);
}

void raise_numeric_property(IRawElementProviderSimple* provider,
                            PROPERTYID property,
                            double old_value,
                            double new_value) {
    VARIANT old_variant{};
    VARIANT new_variant{};
    old_variant.vt = VT_R8;
    old_variant.dblVal = old_value;
    new_variant.vt = VT_R8;
    new_variant.dblVal = new_value;
    UiaRaiseAutomationPropertyChangedEvent(provider, property, old_variant, new_variant);
}

} // namespace

int win32_uia_control_type(AccessibleRole role, std::string_view type_name) {
    // Type-name special cases mirror the macOS bridge's mapping; type_name may
    // arrive bare or namespaced, hence the suffix match.
    const auto type_matches = [type_name](std::string_view type) {
        return type_name == type || type_name.ends_with("::" + std::string(type));
    };
    if (type_matches("ComboBox")) {
        return UIA_ComboBoxControlTypeId;
    }
    if (type_matches("TextArea")) {
        // Multi-line edit; Document replaces Edit once text-range support
        // lands.
        return UIA_EditControlTypeId;
    }
    if (type_matches("Switch")) {
        // UIA has no switch control type; a switch is an on/off checkbox.
        return UIA_CheckBoxControlTypeId;
    }
    switch (role) {
    case AccessibleRole::Button:
        return UIA_ButtonControlTypeId;
    case AccessibleRole::CheckBox:
    case AccessibleRole::ToggleButton:
        return UIA_CheckBoxControlTypeId;
    case AccessibleRole::RadioButton:
        return UIA_RadioButtonControlTypeId;
    case AccessibleRole::Link:
        return UIA_HyperlinkControlTypeId;
    case AccessibleRole::Label:
    case AccessibleRole::Status:
        return UIA_TextControlTypeId;
    case AccessibleRole::TextInput:
        return UIA_EditControlTypeId;
    case AccessibleRole::Slider:
        return UIA_SliderControlTypeId;
    case AccessibleRole::SpinButton:
        return UIA_SpinnerControlTypeId;
    case AccessibleRole::ProgressBar:
    case AccessibleRole::Meter:
        return UIA_ProgressBarControlTypeId;
    case AccessibleRole::List:
        return UIA_ListControlTypeId;
    case AccessibleRole::ListItem:
        return UIA_ListItemControlTypeId;
    case AccessibleRole::Menu:
        return UIA_MenuControlTypeId;
    case AccessibleRole::MenuBar:
        return UIA_MenuBarControlTypeId;
    case AccessibleRole::MenuItem:
        return UIA_MenuItemControlTypeId;
    case AccessibleRole::Tab:
        return UIA_TabItemControlTypeId;
    case AccessibleRole::TabList:
        return UIA_TabControlTypeId;
    case AccessibleRole::Tree:
        return UIA_TreeControlTypeId;
    case AccessibleRole::TreeItem:
        return UIA_TreeItemControlTypeId;
    case AccessibleRole::Grid:
        return UIA_DataGridControlTypeId;
    case AccessibleRole::GridCell:
        return UIA_DataItemControlTypeId;
    case AccessibleRole::Image:
        return UIA_ImageControlTypeId;
    case AccessibleRole::Toolbar:
        return UIA_ToolBarControlTypeId;
    case AccessibleRole::Separator:
        return UIA_SeparatorControlTypeId;
    case AccessibleRole::ScrollBar:
        return UIA_ScrollBarControlTypeId;
    case AccessibleRole::Dialog:
    case AccessibleRole::Group:
    case AccessibleRole::Navigation:
    case AccessibleRole::TabPanel:
        return UIA_GroupControlTypeId;
    case AccessibleRole::Window:
        return UIA_WindowControlTypeId;
    default:
        return UIA_CustomControlTypeId;
    }
}

struct Win32UiaBridge::Impl {
    UiaSite site;
    // Owning reference to the concrete root; site.root holds the handed-out
    // interface reference. Both are released in disconnect().
    UiaRootFragment* root = nullptr;
    std::optional<AccessibleId> last_focused;
    // Menu element exposed during the previous synchronization (0 = none);
    // drives the UIA menu-mode start/end events.
    AccessibleId open_menu_id = 0;
};

Win32UiaBridge::Win32UiaBridge(HWND hwnd, Window& owner) : impl_(std::make_unique<Impl>()) {
    impl_->site.hwnd = hwnd;
    impl_->site.window = &owner;
    impl_->site.tree = std::make_unique<AccessibilityTree>(owner);
    impl_->root = new UiaRootFragment(&impl_->site);
    impl_->site.root = impl_->root;
    impl_->site.root_simple = impl_->root;
}

Win32UiaBridge::~Win32UiaBridge() {
    disconnect();
}

LRESULT Win32UiaBridge::handle_get_object(WPARAM wparam, LPARAM lparam) {
    if (!is_uia_request(lparam)) {
        return 0;
    }
    impl_->site.clients_connected = true;
    return UiaReturnRawElementProvider(impl_->site.hwnd, wparam, lparam, impl_->root);
}

void Win32UiaBridge::disconnect() {
    auto& site = impl_->site;
    if (site.root == nullptr) {
        return; // already disconnected
    }
    // Invalidate every object clients may still hold, then drop the site's
    // owning references so each provider is destroyed exactly once its last
    // reference is gone.
    site.alive->store(false);
    for (auto& [id, provider] : site.providers) {
        (void)id;
        auto* fragment = static_cast<UiaFragment*>(provider);
        UiaDisconnectProvider(fragment);
        fragment->Release();
    }
    site.providers.clear();
    UiaDisconnectProvider(impl_->root);
    site.root.Reset();
    site.root_simple.Reset();
    impl_->root->Release();
    impl_->root = nullptr;
    // The tree itself outlives the providers by construction (providers only
    // hold the site pointer), but resetting keeps teardown explicit.
    site.tree.reset();
    site.reported.clear();
    site.initial_population_done = false;
    site.clients_connected = false;
}

void Win32UiaBridge::synchronize() {
    auto& site = impl_->site;
    if (!site.clients_connected) {
        return; // no client ever asked for the tree; nothing to maintain
    }
    // Retire providers of destroyed widgets regardless of listeners, so their
    // references do not outlive the widgets they describe.
    for (const AccessibleId id : site.tree->purge()) {
        retire_fragment(site, id);
    }

    // Walk the exposed tree and diff against the last reported state so
    // clients hear property and structure changes (the same full-walk model
    // the AT-SPI bridge uses for its snapshot diffs). The cache is kept fresh
    // even without listeners so a newly attached client is not flooded with
    // spurious change events.
    const bool listeners = UiaClientsAreListening() != FALSE;
    const bool raise_events = listeners && site.initial_population_done;

    std::vector<AccessibleId> exposed;
    std::vector<AccessibleId> stack = site.tree->root_children();
    while (!stack.empty()) {
        const auto id = stack.back();
        stack.pop_back();
        exposed.push_back(id);
        for (const auto child : site.tree->children(id)) {
            stack.push_back(child);
        }
    }

    std::unordered_set<AccessibleId> live;
    live.reserve(exposed.size());
    // Menu elements surface only while a context menu or menu-bar dropdown is
    // open, so their presence in the exposure is the menu-mode signal.
    AccessibleId open_menu_id = 0;
    for (const auto id : exposed) {
        live.insert(id);
        const auto info = site.tree->info(id);
        if (!info.has_value()) {
            continue;
        }
        if (info->role == AccessibleRole::Menu && open_menu_id == 0) {
            open_menu_id = id;
        }
        UiaReportedState next{
            .name = info->name,
            .value = info->value,
            .checked = toggle_state(info->state),
            .selected = (info->state & StateFlags::Selected) != StateFlags::None,
            .enabled = info->enabled,
            .has_numeric_range = info->numeric_range.has_value(),
        };
        const auto found = site.reported.find(id);
        if (found == site.reported.end()) {
            if (raise_events) {
                raise_structure_changed(site, id, StructureChangeType_ChildAdded);
            }
            site.reported.emplace(id, std::move(next));
            continue;
        }
        if (raise_events) {
            auto* provider = site.fragment_for(id);
            const auto& previous = found->second;
            if (previous.name != next.name) {
                raise_string_property(provider, UIA_NamePropertyId, previous.name, next.name);
            }
            if (previous.value != next.value) {
                // Range widgets report their value through the range pattern
                // property id; everything else through Value.
                if (next.has_numeric_range) {
                    raise_numeric_property(provider,
                                           UIA_RangeValueValuePropertyId,
                                           parse_accessible_number(previous.value).value_or(0.0),
                                           parse_accessible_number(next.value).value_or(0.0));
                } else {
                    raise_string_property(
                        provider, UIA_ValueValuePropertyId, previous.value, next.value);
                }
            }
            if (previous.checked != next.checked) {
                VARIANT before{}, after{};
                before.vt = after.vt = VT_I4;
                before.lVal = previous.checked;
                after.lVal = next.checked;
                UiaRaiseAutomationPropertyChangedEvent(
                    provider, UIA_ToggleToggleStatePropertyId, before, after);
            }
            if (previous.selected != next.selected) {
                raise_bool_property(provider,
                                    UIA_SelectionItemIsSelectedPropertyId,
                                    previous.selected,
                                    next.selected);
            }
            if (previous.enabled != next.enabled) {
                raise_bool_property(
                    provider, UIA_IsEnabledPropertyId, previous.enabled, next.enabled);
            }
            if (info->role == AccessibleRole::Status &&
                (previous.name != next.name || previous.value != next.value)) {
                // Status elements are live regions: content changes announce.
                UiaRaiseAutomationEvent(provider, UIA_LiveRegionChangedEventId);
            }
        }
        found->second = std::move(next);
    }

    // Elements that vanished from the exposure (hidden, closed popup, or
    // replaced by a modal): retire their providers and let clients know.
    for (auto it = site.reported.begin(); it != site.reported.end();) {
        const auto id = it->first;
        if (live.contains(id)) {
            ++it;
            continue;
        }
        it = site.reported.erase(it);
        if (raise_events) {
            raise_structure_changed(site, id, StructureChangeType_ChildRemoved);
        }
        retire_fragment(site, id);
    }
    site.initial_population_done = true;

    if (raise_events) {
        if (open_menu_id != 0 && impl_->open_menu_id == 0) {
            // Menu mode started on the newly open menu.
            UiaRaiseAutomationEvent(site.fragment_for(open_menu_id), UIA_MenuModeStartEventId);
        } else if (open_menu_id == 0 && impl_->open_menu_id != 0) {
            // The menu itself left the exposure; announce the end on the root,
            // the surviving scope clients still hold.
            UiaRaiseAutomationEvent(site.root_simple.Get(), UIA_MenuModeEndEventId);
        }
    }
    impl_->open_menu_id = open_menu_id;

    if (!listeners) {
        return;
    }
    const auto focused = site.tree->focused();
    if (focused == impl_->last_focused) {
        return;
    }
    impl_->last_focused = focused;
    if (focused.has_value()) {
        UiaRaiseAutomationEvent(site.fragment_for(*focused), UIA_AutomationFocusChangedEventId);
    }
}

void win32_uia_disconnect_all_providers() {
    // UIA core retains cross-apartment bookkeeping for every provider it has
    // seen; without an explicit disconnect that state survives OleUninitialize
    // and poisons the next OleInitialize on the same thread.
    UiaDisconnectAllProviders();
}

} // namespace nk::detail
