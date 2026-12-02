#include "MpvApi.h"
#include "Platform.h"
#include <mutex>

namespace yta
{
static bool Resolve( void* lib, MpvApi& api )
{
	bool allFound = true;
#define YTA_MPV_FN( name )                                                       \
	api.name = reinterpret_cast< decltype( api.name ) >( GetLibrarySymbol( lib, #name ) ); \
	if( !api.name )                                                              \
	{                                                                            \
		api.error += std::string( "missing symbol " ) + #name + "; ";            \
		allFound = false;                                                        \
	}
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
	return allFound;
}

const MpvApi& GetMpv()
{
	static MpvApi api;
	static std::once_flag once;
	std::call_once( once, []() {
		std::string errors;
#if defined( __APPLE__ )
		// Downloaded zips mark everything as quarantined; dlopen of the bundled
		// libmpv (and its dependencies) can be refused because of that.
		ClearQuarantineInDir( HelpersDir() + "/../Frameworks" );
#endif
		for( const auto& candidate : LibMpvCandidates() )
		{
			// Bare names (Linux) are left to the system loader; full paths must exist.
			bool isBareName = candidate.find_first_of( "/\\" ) == std::string::npos;
			if( !isBareName && !FileExists( candidate ) )
				continue;
			std::string err;
			void* lib = LoadDynamicLibrary( candidate, err );
			if( !lib )
			{
				errors += candidate + ": " + err + "\n";
				LogF( "Could not load %s: %s", candidate.c_str(), err.c_str() );
				continue;
			}
			api.error.clear();
			if( !Resolve( lib, api ) )
			{
				errors += candidate + ": " + api.error + "\n";
				continue;
			}
			unsigned long version = api.mpv_client_api_version();
			if( ( version >> 16 ) < 2 )
			{
				errors += candidate + ": libmpv too old (client API " + std::to_string( version >> 16 ) + "." +
				          std::to_string( version & 0xffff ) + ", need 2.x)\n";
				continue;
			}
			api.loadedFrom = candidate;
			api.ok         = true;
			LogF( "libmpv loaded from %s (client API %lu.%lu)", candidate.c_str(), version >> 16, version & 0xffff );
			return;
		}
		api.ok    = false;
		api.error = "libmpv not found. Looked in:\n";
		for( const auto& c : LibMpvCandidates() )
			api.error += "  " + c + "\n";
		if( !errors.empty() )
			api.error += "Errors:\n" + errors;
		Log( api.error );
	} );
	return api;
}

}// namespace yta
