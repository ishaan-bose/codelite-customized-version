#include "CompletionItem.h"

void LSP::CompletionItem::FromJSON(const JSONItem& json)
{
    m_label = json.namedObject("label").toString();
    m_kind = json.namedObject("kind").toInt(m_kind);
    m_detail = json.namedObject("detail").toString();
    m_module = json["labelDetails"]["description"].toString();
    // Rust: "(use std::collections::HashMap)". This says more than the description, which is the same as the detail
    if (json["data"].hasNamedObject("imports")) {
        m_module = json["labelDetails"]["detail"].toString();
        if (m_module.StartsWith("(") && m_module.EndsWith(")")) {
            m_module = m_module.Mid(1, m_module.length() - 2);
        }
    }

    // parse the documentation
    auto doc = json.namedObject("documentation");
    if (doc.isOk()) {
        if (doc.isString()) {
            // plain string, nothing more to be done here
            m_documentation.SetKind("plaintext");
            m_documentation.SetValue(doc.toString());
        } else {
            // an object of type MarkupContent
            m_documentation.FromJSON(doc);
        }
    }

    m_resolveJson.clear();
    m_hasLazyEdits = json["data"].hasNamedObject("imports") && !json.hasNamedObject("additionalTextEdits");
    if ((!doc.isOk() || m_hasLazyEdits) && json.hasNamedObject("data")) {
        m_resolveJson = json.format(false);
    }

    m_filterText = json.namedObject("filterText").toString();
    m_insertText = json.namedObject("insertText").toString();
    m_insertTextFormat = json.namedObject("insertTextFormat").fromNumber(kFormatPlainText);
    // According to the spec: when `sortText` is missing, the label is used
    m_sortText = json.namedObject("sortText").toString(m_label);
    m_vAdditionalText.clear();
    if (json.hasNamedObject("additionalTextEdits")) {
        JSONItem additionalTextEdits = json.namedObject("additionalTextEdits");
        int count = additionalTextEdits.arraySize();
        for (int i = 0; i < count; ++i) {
            auto edit = std::make_shared<TextEdit>();
            edit->FromJSON(additionalTextEdits.arrayItem(i));
            m_vAdditionalText.push_back(edit);
        }
    }

    m_insertText.Trim().Trim(false);
    m_label.Trim().Trim(false);
    m_detail.Trim().Trim(false);
    m_documentation.SetValue(wxString(m_documentation.GetValue()).Trim().Trim(false));
    if (json.hasNamedObject("textEdit") && !json.namedObject("textEdit").isNull()) {
        m_textEdit.reset(new LSP::TextEdit());
        m_textEdit->FromJSON(json.namedObject("textEdit"));
    }
}
