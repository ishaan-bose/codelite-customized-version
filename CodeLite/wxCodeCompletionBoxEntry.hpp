//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// Copyright            : (C) 2015 Eran Ifrah
// File name            : wxCodeCompletionBoxEntry.h
//
// -------------------------------------------------------------------------
// A
//              _____           _      _     _ _
//             /  __ \         | |    | |   (_) |
//             | /  \/ ___   __| | ___| |    _| |_ ___
//             | |    / _ \ / _  |/ _ \ |   | | __/ _ )
//             | \__/\ (_) | (_| |  __/ |___| | ||  __/
//              \____/\___/ \__,_|\___\_____/_|\__\___|
//
//                                                  F i l e
//
//    This program is free software; you can redistribute it and/or modify
//    it under the terms of the GNU General Public License as published by
//    the Free Software Foundation; either version 2 of the License, or
//    (at your option) any later version.
//
//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "LSP/basic_types.h"
#include "codelite_exports.h"
#include "database/entry.h" // TagEntryPtr

#include <memory>
#include <vector>
#include <wx/bitmap.h>
#include <wx/clntdata.h>
#include <wx/gdicmn.h>
#include <wx/string.h>

class wxStyledTextCtrl;
class WXDLLIMPEXP_CL wxCodeCompletionBoxEntry
{
public:
    enum eFlags {
        kIsFunction = (1 << 0),
        kIsTemplate = (1 << 1),
        kIsSnippet = (1 << 2),
        kIsTemplateFunction = (1 << 3),
        kIsLSPSnippet = (1 << 4),
    };

protected:
    wxString m_text;
    wxString m_comment;
    wxString m_resolveJson; // see LSP::CompletionItem::GetResolveJson()
    bool m_hasLazyEdits = false;
    wxString m_insertText;
    wxString m_filterText;
    wxString m_kindName;
    LSP::Range m_insertRange;
    std::vector<LSP::TextEdit> m_additionalEdits;
    int m_imgIndex;
    wxClientData* m_clientData;
    wxRect m_itemRect;
    friend class wxCodeCompletionBox;
    TagEntryPtr m_tag; // Internal
    int m_weight;
    int m_serverIndex = wxNOT_FOUND; // Internal
    wxBitmap m_alternateBitmap;
    wxString m_signature; // when IsFunction() is true
    size_t m_flags = 0;

protected:
    void EnableFlag(bool b, eFlags f)
    {
        if (b) {
            this->m_flags |= f;
        } else {
            this->m_flags &= ~f;
        }
    }

    bool HasFlag(eFlags f) const { return this->m_flags & f; }

public:
    using Ptr_t = std::shared_ptr<wxCodeCompletionBoxEntry>;
    using Vec_t = std::vector<wxCodeCompletionBoxEntry::Ptr_t>;

public:
    wxCodeCompletionBoxEntry(const wxString& text, int imgId = wxNOT_FOUND, wxClientData* userData = nullptr)
        : m_text(text)
        , m_insertText(text)
        , m_imgIndex(imgId)
        , m_clientData(userData)
        , m_weight(0)
    {
    }

    wxCodeCompletionBoxEntry(const wxString& text, const wxBitmap& bmp, wxClientData* userData = nullptr)
        : m_text(text)
        , m_insertText(text)
        , m_imgIndex(wxNOT_FOUND)
        , m_clientData(userData)
        , m_weight(0)
        , m_alternateBitmap(bmp)
    {
    }

    wxCodeCompletionBoxEntry(const wxString& text,
                             const wxBitmap& bmp,
                             const wxString& helpText,
                             wxClientData* userData = nullptr)
        : m_text(text)
        , m_comment(helpText)
        , m_insertText(text)
        , m_imgIndex(wxNOT_FOUND)
        , m_clientData(userData)
        , m_weight(0)
        , m_alternateBitmap(bmp)
    {
    }

    virtual ~wxCodeCompletionBoxEntry()
    {
        wxDELETE(m_clientData);
        m_imgIndex = wxNOT_FOUND;
        m_text.Clear();
    }

    void SetInsertRange(const LSP::Range& insertRange) { this->m_insertRange = insertRange; }
    void SetInsertText(const wxString& insertText) { this->m_insertText = insertText; }
    const LSP::Range& GetInsertRange() const { return m_insertRange; }
    const wxString& GetInsertText() const { return m_insertText; }

    void SetIsFunction(bool isFunction) { EnableFlag(isFunction, kIsFunction); }
    bool IsFunction() const { return HasFlag(kIsFunction); }

    void SetIsTemplateFunction(bool isTemplateFunction) { EnableFlag(isTemplateFunction, kIsTemplateFunction); }
    bool IsTemplateFunction() const { return HasFlag(kIsTemplateFunction); }

    void SetIsSnippet(bool isSnippet) { EnableFlag(isSnippet, kIsSnippet); }
    bool IsSnippet() const { return HasFlag(kIsSnippet); }

    void SetSignature(const wxString& signature) { this->m_signature = signature; }
    const wxString& GetSignature() const { return m_signature; }

    /// The insert text has fields to fill in: `${1:name}` (see Snippet). The other kind of snippet, IsSnippet(), has
    /// only a `|` for the place of the caret
    void SetIsLSPSnippet(bool isSnippet) { EnableFlag(isSnippet, kIsLSPSnippet); }
    bool IsLSPSnippet() const { return HasFlag(kIsLSPSnippet); }

    /// What the user types is compared with this text. By default: the text of the entry
    void SetFilterText(const wxString& filterText) { this->m_filterText = filterText; }
    const wxString& GetFilterText() const { return m_filterText.empty() ? m_text : m_filterText; }

    /// A short word for what the entry is, for example "function". It is shown next to the text
    void SetKindName(const wxString& kindName) { this->m_kindName = kindName; }
    const wxString& GetKindName() const { return m_kindName; }

    /// Edits in other places of the file, for example an `#include` line
    void SetAdditionalEdits(const std::vector<LSP::TextEdit>& edits) { this->m_additionalEdits = edits; }
    const std::vector<LSP::TextEdit>& GetAdditionalEdits() const { return m_additionalEdits; }

    /**
     * @brief return the associated tag (might be null)
     */
    TagEntryPtr GetTag() const { return m_tag; }

    /**
     * @brief helper method for allocating wxCodeCompletionBoxEntry::Ptr
     */
    static wxCodeCompletionBoxEntry::Ptr_t
    New(const wxString& text, int imgId = wxNOT_FOUND, wxClientData* userData = nullptr)
    {
        wxCodeCompletionBoxEntry::Ptr_t pEntry(new wxCodeCompletionBoxEntry(text, imgId, userData));
        return pEntry;
    }

    /**
     * @brief helper method for allocating wxCodeCompletionBoxEntry::Ptr
     */
    static wxCodeCompletionBoxEntry::Ptr_t
    New(const wxString& text, const wxBitmap& bmp, wxClientData* userData = nullptr)
    {
        wxCodeCompletionBoxEntry::Ptr_t pEntry(new wxCodeCompletionBoxEntry(text, bmp, userData));
        return pEntry;
    }

    /**
     * @brief helper method for allocating wxCodeCompletionBoxEntry::Ptr
     */
    static wxCodeCompletionBoxEntry::Ptr_t
    New(const wxString& text, const wxString& helpText, const wxBitmap& bmp, wxClientData* userData = nullptr)
    {
        wxCodeCompletionBoxEntry::Ptr_t pEntry(new wxCodeCompletionBoxEntry(text, bmp, helpText, userData));
        return pEntry;
    }

    void SetWeight(int weight) { this->m_weight = weight; }
    int GetWeight() const { return m_weight; }
    void SetImgIndex(int imgIndex) { this->m_imgIndex = imgIndex; }
    void SetText(const wxString& text) { this->m_text = text; }
    int GetImgIndex() const { return m_imgIndex; }
    const wxString& GetText() const { return m_text; }
    /**
     * @brief set client data, deleting the old client data
     * @param clientData
     */
    void SetClientData(wxClientData* clientData)
    {
        wxDELETE(this->m_clientData);
        this->m_clientData = clientData;
    }
    wxClientData* GetClientData() { return m_clientData; }
    void SetComment(const wxString& comment) { this->m_comment = comment; }
    const wxString& GetComment() const { return m_comment; }
    void SetResolveJson(const wxString& json) { this->m_resolveJson = json; }
    const wxString& GetResolveJson() const { return m_resolveJson; }
    /// See LSP::CompletionItem::HasLazyEdits()
    void SetHasLazyEdits(bool b) { m_hasLazyEdits = b; }
    bool HasLazyEdits() const { return m_hasLazyEdits; }
    void SetAlternateBitmap(const wxBitmap& alternateBitmap) { this->m_alternateBitmap = alternateBitmap; }
    const wxBitmap& GetAlternateBitmap() const { return m_alternateBitmap; }
};
