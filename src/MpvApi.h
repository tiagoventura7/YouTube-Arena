#pragma once
// Runtime-loaded libmpv API.
//
// libmpv is not linked at build time. The plugin looks for it next to itself
// (or in a few well-known places, see Platform.cpp) and resolves the functions
// with LoadLibrary/dlopen. That way the plugin still loads in Resolume when
// libmpv is missing and can tell the user what is wrong, and on Windows the
// DLL can be shipped under a unique file name.
#include <string>
#include <mpv/client.h>
#include <mpv/render.h>
#include <mpv/render_gl.h>

namespace yta
{
struct MpvApi
{
#define YTA_MPV_FN( name ) decltype( &::name ) name = nullptr;
	YTA_MPV_FN( mpv_client_api_version )
	YTA_MPV_FN( mpv_error_string )
	YTA_MPV_FN( mpv_create )
	YTA_MPV_FN( mpv_initialize )
	YTA_MPV_FN( mpv_terminate_destroy )
	YTA_MPV_FN( mpv_set_option_string )
	YTA_MPV_FN( mpv_set_property_string )
	YTA_MPV_FN( mpv_command )
	YTA_MPV_FN( mpv_wait_event )
	YTA_MPV_FN( mpv_wakeup )
	YTA_MPV_FN( mpv_request_log_messages )
	YTA_MPV_FN( mpv_event_name )
	YTA_MPV_FN( mpv_render_context_create )
	YTA_MPV_FN( mpv_render_context_free )
	YTA_MPV_FN( mpv_render_context_render )
	YTA_MPV_FN( mpv_render_context_update )
#undef YTA_MPV_FN

	std::string loadedFrom;
	std::string error;
	bool ok = false;
};

/// Loads libmpv once per process. Thread-safe. Check `ok` / `error`.
const MpvApi& GetMpv();

}// namespace yta
