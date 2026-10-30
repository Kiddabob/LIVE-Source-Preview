#include "live-preview-manager.hpp"

#include <memory>

#include <QMainWindow>

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/base.h>

OBS_DECLARE_MODULE()
MODULE_EXPORT const char *obs_module_name(void)
{
    return "Live Source Preview";
}

MODULE_EXPORT const char *obs_module_description(void)
{
    return "Adds scene-specific live video previews and optional quick-toggle controls to OBS Sources-list rows.";
}

static std::unique_ptr<LivePreviewManager> g_manager;

bool obs_module_load(void)
{
#ifdef _WIN32
    auto *mainWindow = static_cast<QMainWindow *>(obs_frontend_get_main_window());
    if (!mainWindow) {
        blog(LOG_ERROR, "[Live Source Preview] OBS main window was unavailable.");
        return false;
    }

    g_manager = std::make_unique<LivePreviewManager>(mainWindow);
    g_manager->start();
    return true;
#else
    blog(LOG_ERROR, "[Live Source Preview] Version 1.3.0 currently supports Windows x64 only.");
    return false;
#endif
}

void obs_module_unload(void)
{
    if (g_manager) {
        g_manager->stop();
        g_manager.reset();
    }
}
