#include "GLGizmoUtils.hpp"

#include "slic3r/GUI/ImGuiWrapper.hpp"
#include "slic3r/GUI/GLCanvas3D.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/I18N.hpp"
#include "GLGizmosManager.hpp"

#include <algorithm>
#include <cstddef>
#include <string>

#include <imgui/imgui.h>
#include <wx/utils.h>

// BambuOrca: Bambu Studio flavoured version of OrcaSlicer's GLGizmoUtils, used by the ported Texture
// Displacement gizmo. Buttons use Bambu's tooltip icons and Bambu's green confirm style so the panel looks
// like the other Bambu painting gizmos.

namespace Slic3r::GUI::GLGizmoUtils {

void render_tooltip_button(ImGuiWrapper *imgui_wrapper, const GLCanvas3D &canvas, const std::vector<std::pair<wxString, wxString>> &shortcuts, float x, float y)
{
    auto &gizmos_manager = const_cast<GLCanvas3D &>(canvas).get_gizmos_manager();
    ImTextureID normal_id = gizmos_manager.get_icon_texture_id(GLGizmosManager::MENU_ICON_NAME::IC_TOOLBAR_TOOLTIP);
    ImTextureID hover_id  = gizmos_manager.get_icon_texture_id(GLGizmosManager::MENU_ICON_NAME::IC_TOOLBAR_TOOLTIP_HOVER);

    float caption_max = 0.f;
    for (const auto &item : shortcuts)
        caption_max = std::max(caption_max, imgui_wrapper->calc_text_size(item.first).x);
    caption_max += imgui_wrapper->calc_text_size(wxString(": ")).x + 15.f;

    const float font_size   = ImGui::GetFontSize();
    const ImVec2 button_size = ImVec2(font_size * 1.8f, font_size * 1.3f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0, ImGui::GetStyle().FramePadding.y});
    ImGui::ImageButton3(normal_id, hover_id, button_size);
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip2(ImVec2(x, y));
        for (const auto &item : shortcuts) {
            imgui_wrapper->text_colored(ImGuiWrapper::COL_ACTIVE, item.first + ": ");
            ImGui::SameLine(caption_max);
            imgui_wrapper->text_colored(ImGuiWrapper::COL_WINDOW_BG, item.second);
        }
        ImGui::EndTooltip();
    }
    ImGui::PopStyleVar(2);
}

static bool link_button(const char *id_label, const std::string &tip, const char *url)
{
    const bool clicked = ImGui::SmallButton(id_label);
    if (url != nullptr && *url != '\0' && clicked)
        wxLaunchDefaultBrowser(wxString::FromUTF8(url));
    if (ImGui::IsItemHovered()) {
        std::string text = tip;
        if (url != nullptr && *url != '\0')
            text += std::string("\n") + url;
        wxGetApp().imgui()->tooltip(text, -1.f);
    }
    return clicked;
}

bool render_wiki_guide_button(const GLCanvas3D & /*canvas*/, float /*scale*/, const char *url)
{
    const std::string label = _u8L("Guide") + "##wiki_guide_btn";
    return link_button(label.c_str(), _u8L("Wiki Guide"), url);
}

bool render_video_guide_button(const GLCanvas3D & /*canvas*/, float /*scale*/, const char *url)
{
    const std::string label = _u8L("Video") + "##video_guide_btn";
    return link_button(label.c_str(), _u8L("Video Guide"), url);
}

void render_wiki_buttons(ImGuiWrapper * /*imgui_wrapper*/, const GLCanvas3D &canvas, const char *wiki_url, const char *video_url)
{
    render_wiki_guide_button(canvas, 1.f, wiki_url);
    if (video_url != nullptr && *video_url != '\0') {
        ImGui::SameLine();
        render_video_guide_button(canvas, 1.f, video_url);
    }
}

bool toolbar_circular_button(ImTextureID textureID, const char *id, float scale)
{
    const ImVec2 btn_sz  = ImVec2(21 * scale, 21 * scale);
    const ImVec2 icon_sz = ImVec2(15 * scale, 15 * scale);
    const float  btn_pad = (btn_sz.x - icon_sz.x) * .5f;

    const ImVec2 p       = ImGui::GetCursorScreenPos();
    const bool   clicked = ImGui::InvisibleButton(id, btn_sz);
    ImDrawList  *dl      = ImGui::GetWindowDrawList();
    const ImVec4 col     = ImGuiWrapper::COL_BAMBU;
    const ImVec4 col_hvr = ImGuiWrapper::COL_HOVER;
    dl->AddCircleFilled(ImVec2(p.x + btn_sz.x * .5f, p.y + btn_sz.y * .5f), btn_sz.x * .5f,
                        ImGui::ColorConvertFloat4ToU32((ImGui::IsItemActive() || ImGui::IsItemHovered()) ? col_hvr : col));
    dl->AddImage(textureID, ImVec2(p.x + btn_pad, p.y + btn_pad), ImVec2(p.x + btn_sz.x - btn_pad, p.y + btn_sz.y - btn_pad));
    return clicked;
}

void begin_right_aligned_buttons(const std::vector<wxString> &labels)
{
    float       total_width = 0.0f;
    ImGuiStyle &style       = ImGui::GetStyle();
    const float spacing     = style.ItemSpacing.x;
    const float padding     = style.FramePadding.x * 2.0f;
    for (size_t i = 0; i < labels.size(); ++i) {
        total_width += ImGuiWrapper::calc_text_size(labels[i]).x + padding;
        if (i + 1 < labels.size())
            total_width += spacing;
    }
    float avail = ImGui::GetContentRegionAvail().x;
    if (total_width > avail) {
        ImGui::NewLine();
        avail = ImGui::GetContentRegionAvail().x;
    }
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, avail - total_width));
}

// Orca calls this its "orca button style"; in BambuOrca-Studio it is Bambu's green confirm button.
void push_orca_button_style() { ImGuiWrapper::push_confirm_button_style(); }
void pop_orca_button_style() { ImGuiWrapper::pop_confirm_button_style(); }

} // namespace Slic3r::GUI::GLGizmoUtils
