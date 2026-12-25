#pragma once

#include "clSettingsAccess.hpp"
#include "cl_command_event.h"
#include "codelite_exports.h"

#include <functional>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>
#include <wx/any.h>
#include <wx/arrstr.h>
#include <wx/colour.h>
#include <wx/panel.h>
#include <wx/window.h>

enum class LineKind {
    UNKNOWN,
    COLOUR,
    CHOICE,
    TEXT_EDIT,
    CHECKBOX,
    FILE_PICKER,
    DIR_PICKER,
    INTEGER,
    BUTTON,
    LANGUAGE_PICKER,
};

struct WXDLLIMPEXP_SDK LineData {
    LineKind line_kind = LineKind::UNKNOWN;
    wxAny value;
    std::function<void(const wxString&, const wxAny&)> callback = nullptr;
};

struct clPropertiesCell; // the data of a row (private to clPropertiesPage.cpp)
class clPropertiesView;  // draws the rows (private to clPropertiesPage.cpp)

/// A page of settings. Each row shows a name, an optional description below it, and its value at the right. A click
/// anywhere on the row (or Space / Enter) changes the value: a checkbox is toggled, a text is edited in place, any
/// other value is changed with a menu or a dialog
class WXDLLIMPEXP_SDK clPropertiesPage : public wxPanel
{
public:
    using Callback_t = std::function<void(const wxString&, const wxAny&)>;
    clPropertiesPage(wxWindow* parent, wxWindowID id = wxID_ANY);
    virtual ~clPropertiesPage();

    void AddProperty(const wxString& label,
                     const wxArrayString& choices,
                     size_t sel,
                     clPropertiesPage::Callback_t update_cb);
    void AddProperty(const wxString& label,
                     const std::vector<wxString>& choices,
                     size_t sel,
                     clPropertiesPage::Callback_t update_cb);
    void AddProperty(const wxString& label,
                     const std::vector<wxString>& choices,
                     const wxString& selection,
                     clPropertiesPage::Callback_t update_cb);
    void AddProperty(const wxString& label,
                     const wxArrayString& choices,
                     const wxString& selection,
                     clPropertiesPage::Callback_t update_cb);

    void AddProperty(const wxString& label, bool checked, clPropertiesPage::Callback_t update_cb);
    void AddProperty(const wxString& label, const wxString& value, clPropertiesPage::Callback_t update_cb);
    void AddProperty(const wxString& label, const char* value, clPropertiesPage::Callback_t update_cb)
    {
        AddProperty(label, wxString(value), std::move(update_cb));
    }
    void AddProperty(const wxString& label, const wxColour& value, clPropertiesPage::Callback_t update_cb);
    void AddProperty(const wxString& label, long value, clPropertiesPage::Callback_t update_cb);
    void AddProperty(const wxString& label, int value, clPropertiesPage::Callback_t update_cb)
    {
        AddProperty(label, (long)value, std::move(update_cb));
    }

    void AddPropertyFilePicker(const wxString& label, const wxString& path, clPropertiesPage::Callback_t update_cb);
    void AddPropertyDirPicker(const wxString& label, const wxString& path, clPropertiesPage::Callback_t update_cb);
    void AddPropertyLanguagePicker(const wxString& label,
                                   const wxArrayString& langs,
                                   clPropertiesPage::Callback_t update_cb);
    void AddPropertyButton(const wxString& label, const wxString& button_label, clPropertiesPage::Callback_t update_cb);
    void AddHeader(const wxString& label);

    /// Explain the row that was added last. `keywords` are not shown, but SetFilter() finds them
    void Describe(const wxString& description, const wxString& keywords = wxEmptyString);
    /// The row that was added last is rarely used: show it below the "Additional" line at the end of the page. The rows
    /// there are hidden until the user opens it
    void MoveToAdditional();
    /// The smallest and the largest number for the row that was added last. Other numbers are changed to the nearest
    /// one
    void SetRange(long min, long max);
    /// The line of the row that was added last
    size_t GetLastLine() const { return m_cells.size() - 1; }
    /// Change the texts of a row that was added with AddPropertyButton(). The label can not be changed: the row is
    /// found by it, for example from the Command Palette
    void SetButtonTexts(size_t line, const wxString& button_label, const wxString& description);

    /// Show only the rows that match all the words of `text`. Returns the number of matching rows
    size_t SetFilter(const wxString& text);

    /// When set, the callbacks are called by ApplyChanges() and not immediately. Buttons are not affected
    void SetDeferChanges(bool defer) { m_deferChanges = defer; }
    void ApplyChanges();
    bool HasPendingChanges() const { return !m_pending.empty(); }
    /// Give the keyboard to the first row
    void SetFocusOnFirstRow();
    /// Save the value that is being typed now, if any
    void EndEdit();

    bool IsModified() const { return m_isModified; }
    void ClearModified();

    /**
     * @brief call this method to tell the control what we are done adding items
     */
    void Finalize();
    /**
     * @brief tell the control that we are about to add multiple items, so avoid un-needed drawings
     * once done, call `Finalize`
     */
    void Begin();

    /**
     * @brief clear the view and discard all caches
     */
    virtual void Clear();

    void NotifyChange(size_t line);

    /// The labels of all the properties
    wxArrayString GetLabels() const;

    /// The names of all the properties. A name is "header > label": the same label can be below two headers
    wxArrayString GetPropertyNames() const;

    /// The rows with a value (no buttons), as text
    std::vector<clSettingInfo> GetProperties() const;
    /// Change the row with this name, as if the user did it. Returns the reason if the value is not possible
    wxString SetProperty(const wxString& name, const wxString& value);

    /// Select the property with this name, and scroll to it. Returns false if it is not in this page
    bool ShowProperty(const wxString& name);

protected:
    friend class clPropertiesView;

    /// The user clicked a row. `more`: on the "..." at its right side
    void OnActivateLine(size_t line, bool more);
    /// Do the action of a row: toggle it, or show its menu or dialog
    void ActivateRow(size_t line, bool more);

    // Helpers
    void ShowColourPicker(size_t line, const wxColour& colour);
    void ShowLanguagePicker(size_t line, const wxString& langs);
    void ShowTextEditor(size_t line, const wxString& text);
    void ShowStringSelectionMenu(size_t line, const wxArrayString& options);
    void ShowFilePicker(size_t line, const wxString& path);
    void ShowDirPicker(size_t line, const wxString& path);
    void SetNumber(size_t line, const wxString& text);
    void SetText(size_t line, const wxString& text);
    /// Call the callback of a line, now or in ApplyChanges()
    void Commit(size_t line, const wxAny& value);
    void SetModified();

    bool GetLineData(size_t line, const LineData** data) const;

    template <typename T>
    void UpdateLineData(size_t line, LineKind kind, const T& data, clPropertiesPage::Callback_t update_cb)
    {
        if (m_lines.count(line) == 0) {
            m_lines.insert({line, {}});
        }

        // update the values
        LineData& d = m_lines[line];
        d.value = data;
        d.line_kind = kind;
        if (update_cb != nullptr) {
            d.callback = std::move(update_cb);
        }
    }

    template <typename T>
    void UpdateLastLineData(LineKind kind, const T& data, clPropertiesPage::Callback_t update_cb)
    {
        if (m_cells.empty()) {
            return;
        }

        size_t line = m_cells.size() - 1;
        UpdateLineData(line, kind, data, update_cb);
    }

private:
    static wxString GetPropertyName(const clPropertiesCell& cell);
    void AppendRow(const wxString& label, std::unique_ptr<clPropertiesCell> cell);
    /// Change the displayed text of the value of a line and repaint it
    void SetCellText(size_t line, const wxString& text);
    void OnColoursChanged(clCommandEvent& event);

    clPropertiesView* m_view{nullptr};
    std::vector<std::unique_ptr<clPropertiesCell>> m_cells; // one for each line
    std::unordered_map<size_t, LineData> m_lines;
    std::map<size_t, wxAny> m_pending; // the new values that ApplyChanges() will use
    wxString m_header;                 // the header of the rows that are added now
    bool m_deferChanges{false};
    bool m_isModified{false};
    bool m_activating{false}; // a dialog or a menu of a line is pending or shown
    bool m_frozen{false};
};

/// Source control event
class WXDLLIMPEXP_SDK clPropertiesPageEvent : public clCommandEvent
{
public:
    clPropertiesPageEvent(wxEventType commandType = wxEVT_NULL, int winid = 0)
        : clCommandEvent(commandType, winid)
    {
    }
    clPropertiesPageEvent(const clPropertiesPageEvent& event) = default;
    clPropertiesPageEvent& operator=(const clPropertiesPageEvent&) = delete;
    ~clPropertiesPageEvent() override = default;
    wxEvent* Clone() const override { return new clPropertiesPageEvent(*this); }

    const LineData* GetLineKind() const { return m_lineData; }
    void SetLineData(const LineData* kind) { m_lineData = kind; }

    void SetPage(clPropertiesPage* page) { this->m_page = page; }
    clPropertiesPage* GetPage() { return m_page; }

    void SetLabel(const wxString& label) { this->m_label = label; }
    const wxString& GetLabel() const { return m_label; }

private:
    const LineData* m_lineData{nullptr};
    clPropertiesPage* m_page{nullptr};
    wxString m_label;
};

using clPropertiesPageEventFunction = void (wxEvtHandler::*)(clPropertiesPageEvent&);
#define clPropertiesPageEventHandler(func) wxEVENT_HANDLER_CAST(clPropertiesPageEventFunction, func)

wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_PROPERTIES_PAGE_MODIFIED, clPropertiesPageEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_PROPERTIES_PAGE_SAVED, clPropertiesPageEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_PROPERTIES_PAGE_ACTION_BUTTON, clPropertiesPageEvent);
