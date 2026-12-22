#include "clChangeMarkers.hpp"

#include "bookmark_manager.h"
#include "drawingutils.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr int kMarginCursor = 8; // The cursor of the other margins of the editor

/// A small triangle at the top of the line: the lines above it were deleted
void DefineDeletedMarker(wxStyledTextCtrl* ctrl, int width, const wxColour& colour)
{
    const int height = std::max(8, ctrl->TextHeight(0));
    const double triangle_height = std::min(height, width * 2);
    std::vector<unsigned char> pixels(static_cast<size_t>(width) * height * 4, 0);
    for (int y = 0; y < triangle_height; ++y) {
        const double distance = std::abs(y + 0.5 - triangle_height / 2.0) / (triangle_height / 2.0);
        const int filled = static_cast<int>(std::lround(width * (1.0 - distance)));
        for (int x = 0; x < std::max(1, filled); ++x) {
            unsigned char* pixel = &pixels[(static_cast<size_t>(y) * width + x) * 4];
            pixel[0] = colour.Red();
            pixel[1] = colour.Green();
            pixel[2] = colour.Blue();
            pixel[3] = wxALPHA_OPAQUE;
        }
    }
    ctrl->RGBAImageSetWidth(width);
    ctrl->RGBAImageSetHeight(height);
    ctrl->MarkerDefineRGBAImage(smt_git_deleted, pixels.data());
}

wxString GetEol(wxStyledTextCtrl* ctrl)
{
    switch (ctrl->GetEOLMode()) {
    case wxSTC_EOL_CRLF:
        return "\r\n";
    case wxSTC_EOL_CR:
        return "\r";
    default:
        return "\n";
    }
}
} // namespace

namespace clChangeMarkers
{
void SetupMargin(wxStyledTextCtrl* ctrl, int margin, int width)
{
    ctrl->SetMarginType(margin, wxSTC_MARGIN_SYMBOL);
    ctrl->SetMarginMask(margin, mmt_all_git);
    ctrl->SetMarginWidth(margin, width);
    ctrl->SetMarginSensitive(margin, width > 0);
    ctrl->SetMarginCursor(margin, kMarginCursor);
    if (width <= 0) {
        return;
    }

    const bool is_dark = DrawingUtils::IsDark(ctrl->StyleGetBackground(wxSTC_STYLE_DEFAULT));
    ctrl->MarkerDefine(smt_git_added, wxSTC_MARK_FULLRECT);
    ctrl->MarkerSetBackground(smt_git_added, is_dark ? wxColour("#4E9A51") : wxColour("#5DB461"));
    ctrl->MarkerDefine(smt_git_modified, wxSTC_MARK_FULLRECT);
    ctrl->MarkerSetBackground(smt_git_modified, is_dark ? wxColour("#3A8FCC") : wxColour("#4A9FDC"));
    DefineDeletedMarker(ctrl, width, is_dark ? wxColour("#F05050") : wxColour("#D93030"));
}

void Clear(wxStyledTextCtrl* ctrl)
{
    ctrl->MarkerDeleteAll(smt_git_added);
    ctrl->MarkerDeleteAll(smt_git_modified);
    ctrl->MarkerDeleteAll(smt_git_deleted);
}

void Show(wxStyledTextCtrl* ctrl, const std::vector<LineDiff::Hunk>& hunks)
{
    Clear(ctrl);
    const int line_count = ctrl->GetLineCount();
    for (const auto& hunk : hunks) {
        if (hunk.GetKind() == LineDiff::Hunk::Kind::kDeleted) {
            ctrl->MarkerAdd(LineDiff::GetDeletedMarkerLine(hunk, line_count), smt_git_deleted);
            continue;
        }
        const int marker = hunk.GetKind() == LineDiff::Hunk::Kind::kAdded ? smt_git_added : smt_git_modified;
        for (int line = hunk.start; line < hunk.start + hunk.count; ++line) {
            ctrl->MarkerAdd(line, marker);
        }
    }
}

void Revert(wxStyledTextCtrl* ctrl, const LineDiff::Hunk& hunk, const std::vector<std::string_view>& base_lines)
{
    const wxString eol = GetEol(ctrl);
    wxString text;
    for (int i = 0; i < hunk.base_count; ++i) {
        const auto& line = base_lines[hunk.base_start + i];
        if (i > 0) {
            text << eol;
        }
        text << wxString::FromUTF8(line.data(), line.length());
    }

    const int line_count = ctrl->GetLineCount();
    const int end_line = hunk.start + hunk.count;
    int start_pos = 0;
    int end_pos = ctrl->GetLength();
    if (hunk.count > 0 && hunk.base_count > 0) {
        start_pos = ctrl->PositionFromLine(hunk.start);
        end_pos = ctrl->GetLineEndPosition(end_line - 1);
    } else if (hunk.count > 0) {
        // Remove the lines, with one line ending
        if (end_line < line_count) {
            start_pos = ctrl->PositionFromLine(hunk.start);
            end_pos = ctrl->PositionFromLine(end_line);
        } else if (hunk.start > 0) {
            start_pos = ctrl->GetLineEndPosition(hunk.start - 1);
        }
    } else if (hunk.start < line_count) {
        // Bring back deleted lines
        start_pos = end_pos = ctrl->PositionFromLine(hunk.start);
        text << eol;
    } else {
        start_pos = end_pos;
        text.Prepend(eol);
    }

    ctrl->BeginUndoAction();
    ctrl->SetTargetStart(start_pos);
    ctrl->SetTargetEnd(end_pos);
    ctrl->ReplaceTarget(text);
    ctrl->EndUndoAction();
}
} // namespace clChangeMarkers
