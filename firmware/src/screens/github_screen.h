#pragma once

#include <lvgl.h>

#include "services/github_service.h"

class GitHubScreen {
 public:
  void create(lv_obj_t* parent);
  void update(const GitHubSnapshot& snapshot);

 private:
  lv_obj_t* _name = nullptr;
  lv_obj_t* _login = nullptr;
  lv_obj_t* _status = nullptr;
  lv_obj_t* _commits = nullptr;
  lv_obj_t* _pullRequests = nullptr;
  lv_obj_t* _repos = nullptr;
};
