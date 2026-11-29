#pragma once
#include "e1400patch/patch_api.h"
#include "filter_logic.h"
int mf_notifications_install(const E1400PatchApi *api, E1400Target target);
int mf_notifications_shown(int row);
int mf_notifications_set(int row, int shown);
