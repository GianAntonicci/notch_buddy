#include "screens/github_screen.h"

#include <initializer_list>

#include "assets/github_icon.h"
#include "config/display_config.h"

namespace {

constexpr uint32_t kForeground = 0xF0F6FC;
constexpr uint32_t kMuted = 0x9AA8B6;
constexpr uint32_t kAccent = 0x7EC4FF;
constexpr int32_t kMargin = 24;
constexpr int32_t kContentWidth = display_config::kWidth - 2 * kMargin;
constexpr int32_t kHeaderIconGap = 16;
constexpr int32_t kHeaderTextWidth =
    kContentWidth - assets::kGitHubIconWidth - kHeaderIconGap;
constexpr int32_t kGap = 9;
constexpr int32_t kCardWidth = (kContentWidth - 2 * kGap) / 3;

lv_obj_t* addLabel(lv_obj_t* parent, const char* text, const lv_font_t* font,
                   uint32_t color, int32_t x, int32_t y) {
  lv_obj_t* label = lv_label_create(parent);
  lv_label_set_text(label, text);
  lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
  lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN);
  lv_obj_set_pos(label, x, y);
  return label;
}

lv_obj_t* addMetric(lv_obj_t* parent, int32_t column, const char* title,
                    const char* detail) {
  lv_obj_t* card = lv_obj_create(parent);
  lv_obj_remove_style_all(card);
  lv_obj_set_size(card, kCardWidth, 100);
  lv_obj_set_pos(card, kMargin + column * (kCardWidth + kGap), 132);
  lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(card, lv_color_hex(0x111A24), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(card, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_radius(card, 12, LV_PART_MAIN);
  addLabel(card, title, &lv_font_montserrat_14, kForeground, 12, 12);
  addLabel(card, detail, &lv_font_montserrat_12, kMuted, 12, 74);
  return addLabel(card, "--", &lv_font_montserrat_22, kAccent, 12, 37);
}

const char* statusText(GitHubStatus status) {
  switch (status) {
    case GitHubStatus::Loading: return "Conectando ao GitHub";
    case GitHubStatus::Ok: return "Atualizado";
    case GitHubStatus::Offline: return "Sem Wi-Fi";
    case GitHubStatus::NotConfigured: return "Defina GITHUB_USERNAME em secrets.h";
    case GitHubStatus::ProfileNotFound: return "Perfil indisponivel";
    case GitHubStatus::AuthFailed: return "Verifique o token do GitHub";
    case GitHubStatus::RateLimited: return "Limite de consultas do GitHub";
    case GitHubStatus::RequestFailed: return "Falha ao consultar o GitHub";
  }
  return "";
}

void setMetric(lv_obj_t* label, uint32_t count, bool incomplete = false) {
  lv_label_set_text_fmt(label, "%s%lu", incomplete ? "~" : "",
                        static_cast<unsigned long>(count));
}

}  // namespace

void GitHubScreen::create(lv_obj_t* parent) {
  if (parent == nullptr) {
    return;
  }
  addLabel(parent, "GitHub", &lv_font_montserrat_14, kAccent, kMargin, 25);
  _name = addLabel(parent, "Perfil", &lv_font_montserrat_22, kForeground,
                   kMargin, 53);
  _login = addLabel(parent, "", &lv_font_montserrat_14, kMuted, kMargin, 88);
  for (lv_obj_t* label : {_name, _login}) {
    lv_obj_set_width(label, kHeaderTextWidth);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
  }

  lv_obj_t* logo = lv_image_create(parent);
  lv_image_set_src(logo, &assets::kGitHubIcon);
  lv_obj_align(logo, LV_ALIGN_TOP_RIGHT, -kMargin, 34);

  _commits = addMetric(parent, 0, "Commits", "Ultimos 30 dias");
  _pullRequests = addMetric(parent, 1, "PRs abertos", "Autoria do perfil");
  _repos = addMetric(parent, 2, "Repositorios", "Publicos");
  _status = addLabel(parent, statusText(GitHubStatus::Loading),
                     &lv_font_montserrat_12, kMuted, kMargin, 246);
  lv_obj_t* back = addLabel(parent, LV_SYMBOL_LEFT " Spotify",
                            &lv_font_montserrat_12, kMuted, 0, 0);
  lv_obj_align(back, LV_ALIGN_TOP_RIGHT, -kMargin, 246);
}

void GitHubScreen::update(const GitHubSnapshot& snapshot) {
  if (_status == nullptr) {
    return;
  }
  lv_label_set_text_fmt(_status, "%s%s",
                        statusText(snapshot.status),
                        snapshot.hasProfile && snapshot.status != GitHubStatus::Ok
                            ? " (em cache)"
                            : "");
  if (snapshot.hasProfile) {
    lv_label_set_text(_name, snapshot.profile.name);
    lv_label_set_text_fmt(_login, "@%s", snapshot.profile.login);
    setMetric(_commits, snapshot.profile.recentCommits,
              snapshot.profile.commitsIncomplete);
    setMetric(_pullRequests, snapshot.profile.openPullRequests,
              snapshot.profile.pullRequestsIncomplete);
    setMetric(_repos, snapshot.profile.publicRepos);
  }
}
