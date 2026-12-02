#include "Player.h"
#include "Platform.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace yta
{
// ===========================================================================
// Helpers
// ===========================================================================
static std::string ToLower( std::string s )
{
	std::transform( s.begin(), s.end(), s.begin(), []( unsigned char c ) { return (char)std::tolower( c ); } );
	return s;
}

static std::string Trim( const std::string& s )
{
	size_t a = s.find_first_not_of( " \t\r\n\"'" );
	if( a == std::string::npos )
		return std::string();
	size_t b = s.find_last_not_of( " \t\r\n\"'" );
	return s.substr( a, b - a + 1 );
}

static std::string FormatDouble( double v )
{
	std::ostringstream os;
	os.imbue( std::locale::classic() );
	os << v;
	return os.str();
}

/// yt-dlp format selector. Prefers H.264 (cheap to decode everywhere), then
/// anything but AV1, then anything, always capped at `maxHeight`.
static std::string FormatSelector( int maxHeight )
{
	if( maxHeight <= 0 )
		return "bv*+ba/b";
	std::string h = "[height<=" + std::to_string( maxHeight ) + "]";
	return "bv*" + h + "[vcodec^=avc1]+ba[ext=m4a]/"
	       "bv*" + h + "[vcodec!^=av01]+ba/"
	       "bv*" + h + "+ba/"
	       "b" + h + "/b";
}

/// Links that mpv can open directly, without yt-dlp.
static bool IsDirectMedia( const std::string& url )
{
	if( FileExists( url ) )
		return true;
	std::string lower = ToLower( url );
	size_t q          = lower.find_first_of( "?#" );
	std::string path  = q == std::string::npos ? lower : lower.substr( 0, q );
	static const char* exts[] = { ".mp4", ".m4v", ".mov", ".mkv", ".webm", ".m3u8", ".mpd", ".ts", ".avi", ".flv" };
	for( const char* ext : exts )
	{
		size_t n = std::char_traits< char >::length( ext );
		if( path.size() >= n && path.compare( path.size() - n, n, ext ) == 0 )
			return true;
	}
	return lower.rfind( "rtmp://", 0 ) == 0 || lower.rfind( "rtsp://", 0 ) == 0 || lower.rfind( "srt://", 0 ) == 0 ||
	       lower.rfind( "udp://", 0 ) == 0;
}

/// Accept bare video ids ("dQw4w9WgXcQ") and URLs without scheme.
static std::string NormalizeUrl( const std::string& raw )
{
	std::string url = Trim( raw );
	if( url.empty() || FileExists( url ) )
		return url;
	bool hasScheme = url.find( "://" ) != std::string::npos;
	if( !hasScheme )
	{
		bool looksLikeId = url.size() == 11 && std::all_of( url.begin(), url.end(), []( unsigned char c ) {
			                   return std::isalnum( c ) || c == '-' || c == '_';
		                   } );
		if( looksLikeId )
			return "https://www.youtube.com/watch?v=" + url;
		return "https://" + url;
	}
	return url;
}

/// First meaningful line of yt-dlp's output, for the on-screen message.
static std::string FirstErrorLine( const std::string& output )
{
	std::istringstream lines( output );
	std::string line, first;
	while( std::getline( lines, line ) )
	{
		line = Trim( line );
		if( line.empty() )
			continue;
		if( line.rfind( "ERROR:", 0 ) == 0 )
		{
			// Drop yt-dlp's "please report this issue..." boilerplate.
			for( const char* tail : { "; please report", ". Please report", "; Confirm you are" } )
			{
				size_t pos = line.find( tail );
				if( pos != std::string::npos )
					line.erase( pos );
			}
			if( line.size() > 200 )
				line = line.substr( 0, 197 ) + "...";
			return line;
		}
		if( first.empty() )
			first = line;
	}
	return first;
}

// ===========================================================================
// Player
// ===========================================================================
Player::Player()
{
	SetStatus( "Cola um link do YouTube no parâmetro URL (ou copia-o e carrega em Paste URL)", false );
}

void Player::SetStatus( const std::string& text, bool isError )
{
	std::lock_guard< std::mutex > lock( statusMutex );
	if( text == statusText && isError == statusIsError )
		return;
	statusText    = text;
	statusIsError = isError;
	++statusVersion;
	if( !text.empty() )
		LogF( "Status%s: %s", isError ? " (ERROR)" : "", text.c_str() );
}

std::string Player::GetStatus( bool& isError, uint64_t& version ) const
{
	std::lock_guard< std::mutex > lock( statusMutex );
	isError = statusIsError;
	version = statusVersion;
	return statusText;
}

Player::~Player()
{
	// Shutdown() should already have been called from DeInitGL with a
	// current context. If not, at least stop the threads.
	if( renderContext || handle )
		Shutdown();
	StopJob( resolveJob );
	StopJob( updateJob );
}

bool Player::Startup( std::string& error )
{
	if( renderContext )
		return true;

	mpv = &GetMpv();
	if( !mpv->ok )
	{
		error = mpv->error;
		SetStatus( "libmpv não encontrado. Mac: brew install mpv. Windows: falta a pasta YouTubeArena ao lado da DLL.",
		           true );
		return false;
	}

	LogF( "Numeric locale: %s", EnsureCNumericLocale().c_str() );
	handle = mpv->mpv_create();
	if( !handle )
	{
		error = "mpv_create failed (numeric locale is not \"C\"?)";
		SetStatus( "Erro ao criar o mpv (formato numérico do sistema). Envia o log.", true );
		return false;
	}

	State s;
	{
		std::lock_guard< std::mutex > lock( stateMutex );
		s = state;
	}

	auto opt = [ this ]( const char* name, const std::string& value ) {
		int rc = mpv->mpv_set_option_string( handle, name, value.c_str() );
		if( rc < 0 )
			LogF( "mpv option %s=%s failed: %s", name, value.c_str(), mpv->mpv_error_string( rc ) );
	};
	opt( "config", "no" );
	opt( "load-scripts", "no" );
	opt( "vo", "libmpv" );
	opt( "osc", "no" );
	opt( "osd-level", "0" );
	opt( "input-default-bindings", "no" );
	opt( "input-vo-keyboard", "no" );
	opt( "terminal", "no" );
	opt( "idle", "yes" );
	opt( "keep-open", "yes" );
	opt( "ytdl", "no" );
	opt( "cache", "yes" );
	opt( "demuxer-max-bytes", "200MiB" );
	opt( "demuxer-readahead-secs", "20" );
	opt( "network-timeout", "20" );
	opt( "audio-client-name", "YouTube Arena" );
	opt( "audio-display", "no" );
	// We never block the GL thread waiting for a frame's display time.
	opt( "video-timing-offset", "0" );
	// Cheap bilinear scalers: Resolume composites and scales the result again
	// anyway, it keeps the GPU cost per clip low, and the LUT-based default
	// scalers rendered black frames on some (software) GL drivers in testing.
	opt( "scale", "bilinear" );
	opt( "dscale", "bilinear" );
	opt( "cscale", "bilinear" );
	opt( "correct-downscaling", "no" );

	std::string ytdlp = FindYtDlp();
	std::string deno  = FindDeno();
	if( !ytdlp.empty() )
		opt( "script-opts", "ytdl_hook-ytdl_path=" + ytdlp );
	if( !deno.empty() )
		opt( "ytdl-raw-options", "js-runtimes=deno:" + deno );

	// Extra mpv options for troubleshooting, e.g. YTARENA_MPV_OPTIONS="vd-lavc-dr=no;hwdec=no"
	{
		std::istringstream extra( GetEnv( "YTARENA_MPV_OPTIONS" ) );
		std::string kv;
		while( std::getline( extra, kv, ';' ) )
		{
			size_t eq = kv.find( '=' );
			if( eq != std::string::npos )
				opt( Trim( kv.substr( 0, eq ) ).c_str(), Trim( kv.substr( eq + 1 ) ) );
		}
	}

	int rc = mpv->mpv_initialize( handle );
	if( rc < 0 )
	{
		error = std::string( "mpv_initialize failed: " ) + mpv->mpv_error_string( rc );
		SetStatus( "Erro ao iniciar o mpv: " + std::string( mpv->mpv_error_string( rc ) ), true );
		mpv->mpv_terminate_destroy( handle );
		handle = nullptr;
		return false;
	}
	std::string logLevel = GetEnv( "YTARENA_MPV_LOG" );// e.g. "v" or "debug" for troubleshooting
	mpv->mpv_request_log_messages( handle, logLevel.empty() ? "warn" : logLevel.c_str() );

	mpv_opengl_init_params glInit{ &GetGLProcAddress, nullptr };
	mpv_render_param params[] = {
		{ MPV_RENDER_PARAM_API_TYPE, const_cast< char* >( MPV_RENDER_API_TYPE_OPENGL ) },
		{ MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &glInit },
		{ MPV_RENDER_PARAM_INVALID, nullptr },
	};
	rc = mpv->mpv_render_context_create( &renderContext, handle, params );
	if( rc < 0 )
	{
		error         = std::string( "mpv_render_context_create failed: " ) + mpv->mpv_error_string( rc );
		SetStatus( "Erro OpenGL do mpv: " + std::string( mpv->mpv_error_string( rc ) ), true );
		renderContext = nullptr;
		mpv->mpv_terminate_destroy( handle );
		handle = nullptr;
		return false;
	}

	stopWorker = false;
	worker     = std::thread( &Player::WorkerLoop, this );

	Post( [ this ]( mpv_handle* h ) { ApplyAll( h ); } );
	// The plugin calls Open() from its render loop once we are running.

	LogF( "Player started (yt-dlp: %s, deno: %s)", ytdlp.empty() ? "NOT FOUND" : ytdlp.c_str(),
	      deno.empty() ? "not found" : deno.c_str() );
	return true;
}

void Player::Shutdown()
{
	++generation;// invalidates pending loads
	StopJob( resolveJob );

	if( renderContext )
	{
		mpv->mpv_render_context_free( renderContext );
		renderContext = nullptr;
	}
	if( worker.joinable() )
	{
		stopWorker = true;
		if( handle )
			mpv->mpv_wakeup( handle );
		worker.join();
	}
	{
		std::lock_guard< std::mutex > lock( queueMutex );
		queue.clear();
	}
	if( handle )
	{
		mpv->mpv_terminate_destroy( handle );
		handle = nullptr;
	}
}

// ---------------------------------------------------------------------------
// Worker thread
// ---------------------------------------------------------------------------
void Player::Post( std::function< void( mpv_handle* ) > fn )
{
	if( !handle )
		return;
	{
		std::lock_guard< std::mutex > lock( queueMutex );
		queue.push_back( std::move( fn ) );
	}
	mpv->mpv_wakeup( handle );
}

void Player::WorkerLoop()
{
	while( !stopWorker )
	{
		for( ;; )
		{
			std::function< void( mpv_handle* ) > fn;
			{
				std::lock_guard< std::mutex > lock( queueMutex );
				if( queue.empty() )
					break;
				fn = std::move( queue.front() );
				queue.pop_front();
			}
			fn( handle );
			if( stopWorker )
				return;
		}
		mpv_event* ev = mpv->mpv_wait_event( handle, 0.25 );
		while( ev && ev->event_id != MPV_EVENT_NONE && !stopWorker )
		{
			HandleEvent( ev );
			ev = mpv->mpv_wait_event( handle, 0 );
		}
	}
}

void Player::HandleEvent( mpv_event* ev )
{
	switch( ev->event_id )
	{
	case MPV_EVENT_LOG_MESSAGE:
	{
		auto* msg       = (mpv_event_log_message*)ev->data;
		std::string txt = Trim( msg->text ? msg->text : "" );
		LogF( "mpv [%s] %s: %s", msg->level, msg->prefix, txt.c_str() );
		break;
	}
	case MPV_EVENT_FILE_LOADED:
		Log( "mpv: file loaded, playing" );
		SetStatus( "", false );
		break;
	case MPV_EVENT_END_FILE:
	{
		auto* end = (mpv_event_end_file*)ev->data;
		if( end->reason == MPV_END_FILE_REASON_ERROR )
		{
			LogF( "mpv: playback error: %s", mpv->mpv_error_string( end->error ) );
			bool alreadyError;
			{
				std::lock_guard< std::mutex > lock( statusMutex );
				alreadyError = statusIsError;
			}
			if( !alreadyError )// a yt-dlp error explains more than mpv's
				SetStatus( std::string( "Não foi possível abrir o vídeo: " ) + mpv->mpv_error_string( end->error ),
				           true );
		}
		break;
	}
	default:
		break;
	}
}

void Player::SetProp( mpv_handle* h, const char* name, const std::string& value )
{
	int rc = mpv->mpv_set_property_string( h, name, value.c_str() );
	if( rc < 0 )
		LogF( "mpv set %s=%s failed: %s", name, value.c_str(), mpv->mpv_error_string( rc ) );
}

void Player::Command( mpv_handle* h, std::initializer_list< const char* > args )
{
	std::vector< const char* > argv( args );
	argv.push_back( nullptr );
	int rc = mpv->mpv_command( h, argv.data() );
	if( rc < 0 )
		LogF( "mpv command %s failed: %s", argv[ 0 ], mpv->mpv_error_string( rc ) );
}

static const char* HwDecodeValue( HwDecode mode )
{
	switch( mode )
	{
	case HwDecode::Off:
		return "no";
	case HwDecode::Auto:
		return "auto-safe";
	default:
		return "auto-copy";
	}
}

void Player::ApplyFit( mpv_handle* h, FitMode mode )
{
	switch( mode )
	{
	case FitMode::Fill:
		SetProp( h, "keepaspect", "yes" );
		SetProp( h, "panscan", "1.0" );
		break;
	case FitMode::Stretch:
		SetProp( h, "keepaspect", "no" );
		SetProp( h, "panscan", "0.0" );
		break;
	default:
		SetProp( h, "keepaspect", "yes" );
		SetProp( h, "panscan", "0.0" );
		break;
	}
}

void Player::ApplyAll( mpv_handle* h )
{
	State s;
	{
		std::lock_guard< std::mutex > lock( stateMutex );
		s = state;
	}
	SetProp( h, "pause", s.paused ? "yes" : "no" );
	SetProp( h, "loop-file", s.loop ? "inf" : "no" );
	SetProp( h, "speed", FormatDouble( s.speed ) );
	SetProp( h, "volume", FormatDouble( s.volume ) );
	SetProp( h, "mute", s.mute ? "yes" : "no" );
	SetProp( h, "hwdec", HwDecodeValue( s.hwdecode ) );
	SetProp( h, "gpu-dumb-mode", s.compatible ? "yes" : "no" );
	ApplyFit( h, s.fit );
}

void Player::LoadOnWorker( mpv_handle* h, uint64_t gen, const std::string& video, const std::string& audio,
                           bool useYtdlHook )
{
	if( gen != generation.load() )
		return;// a newer Open() superseded this one
	Command( h, { "change-list", "audio-files", "clr", "" } );
	if( !audio.empty() )
		Command( h, { "change-list", "audio-files", "append", audio.c_str() } );
	SetProp( h, "ytdl", useYtdlHook ? "yes" : "no" );
	if( useYtdlHook )
	{
		int maxHeight;
		{
			std::lock_guard< std::mutex > lock( stateMutex );
			maxHeight = state.maxHeight;
		}
		SetProp( h, "ytdl-format", FormatSelector( maxHeight ) );
	}
	if( !useYtdlHook )
		SetStatus( "A abrir o vídeo...", false );// keep a yt-dlp error visible otherwise
	Command( h, { "loadfile", video.c_str(), "replace" } );
}

// ---------------------------------------------------------------------------
// Resolving with yt-dlp (background thread)
// ---------------------------------------------------------------------------
void Player::StopJob( BackgroundJob& job )
{
	{
		std::lock_guard< std::mutex > lock( job.mutex );
		if( job.process )
			job.process->Kill();
	}
	if( job.thread.joinable() )
		job.thread.join();
	std::lock_guard< std::mutex > lock( job.mutex );
	job.process.reset();
}

void Player::StartResolve( uint64_t gen, std::string rawUrl, int maxHeight )
{
	StopJob( resolveJob );

	resolveJob.thread = std::thread( [ this, gen, rawUrl, maxHeight ]() {
		std::string url = NormalizeUrl( rawUrl );
		if( url.empty() )
			return;

		auto loadDirect = [ this, gen, url ]( bool hook ) {
			Post( [ this, gen, url, hook ]( mpv_handle* h ) { LoadOnWorker( h, gen, url, std::string(), hook ); } );
		};

		if( IsDirectMedia( url ) )
		{
			LogF( "Opening direct media: %s", url.c_str() );
			loadDirect( false );
			return;
		}

		std::vector< std::string > candidates = FindYtDlpCandidates();
		if( candidates.empty() )
		{
			Log( "yt-dlp not found - trying mpv directly. Put yt-dlp next to the plugin (see README)." );
			SetStatus( "yt-dlp não encontrado - a tentar abrir diretamente...", false );
			loadDirect( false );
			return;
		}

		std::string deno = FindDeno();
		if( !deno.empty() )
			ClearQuarantine( deno );
		else
			Log( "deno not found: YouTube may fail (yt-dlp needs a JavaScript runtime)" );

		SetStatus( "A obter o vídeo do YouTube...", false );
		std::string lastError;
		for( const std::string& ytdlp : candidates )
		{
			ClearQuarantine( ytdlp );
			std::vector< std::string > args = { ytdlp, "--no-playlist", "--no-warnings", "--no-progress", "-f",
				                                FormatSelector( maxHeight ), "-g" };
			if( !deno.empty() )
			{
				args.push_back( "--js-runtimes" );
				args.push_back( "deno:" + deno );
			}
			std::string cookies;
			{
				std::lock_guard< std::mutex > lock( stateMutex );
				cookies = state.cookiesBrowser;
			}
			if( !cookies.empty() )
			{
				args.push_back( "--cookies-from-browser" );
				args.push_back( cookies );
			}
			args.push_back( url );

			LogF( "Resolving %s with %s (max height %d)...", url.c_str(), ytdlp.c_str(), maxHeight );
			auto process = std::make_shared< ChildProcess >();
			{
				std::lock_guard< std::mutex > lock( resolveJob.mutex );
				resolveJob.process = process;
			}
			std::string err;
			if( !process->Start( args, err ) )
			{
				LogF( "Could not start %s: %s", ytdlp.c_str(), err.c_str() );
				lastError = "não foi possível executar o yt-dlp (" + err + ")";
				continue;
			}
			std::string output;
			int code = process->ReadAllAndWait( output, 90 );
			if( gen != generation.load() )
				return;

			std::vector< std::string > urls;
			std::string other;
			std::istringstream lines( output );
			std::string line;
			while( std::getline( lines, line ) )
			{
				line = Trim( line );
				if( line.rfind( "http", 0 ) == 0 )
					urls.push_back( line );
				else if( !line.empty() )
					other += line + "\n";
			}
			if( !other.empty() )
				LogF( "yt-dlp says:\n%s", other.c_str() );

			if( code == 0 && !urls.empty() )
			{
				std::string video = urls[ 0 ];
				std::string audio = urls.size() > 1 ? urls[ 1 ] : std::string();
				LogF( "Resolved: %zu stream(s)", urls.size() );
				Post( [ this, gen, video, audio ]( mpv_handle* h ) { LoadOnWorker( h, gen, video, audio, false ); } );
				return;
			}

			LogF( "%s failed (exit %d)", ytdlp.c_str(), code );
			if( code < 0 || other.empty() )
			{
				// Killed (e.g. blocked by macOS) or produced nothing: try the next one.
				lastError = "o yt-dlp foi bloqueado ou terminou sem resposta (" + ytdlp + ")";
				continue;
			}
			// A real answer from yt-dlp (video unavailable, sign-in required...): stop here.
			lastError = FirstErrorLine( other );
			if( other.find( "confirm you" ) != std::string::npos && other.find( "not a bot" ) != std::string::npos )
				lastError = "o YouTube pediu a verificação anti-bot. Escolhe o teu browser no parâmetro Cookies "
				            "(com sessão iniciada no YouTube) e carrega em Reload.";
			else if( other.find( "cookies" ) != std::string::npos && other.find( "rror" ) != std::string::npos &&
			         other.find( "browser" ) != std::string::npos )
				lastError = "não foi possível ler os cookies do browser escolhido: " + lastError;
			break;
		}

		LogF( "yt-dlp could not resolve the link - falling back to mpv's ytdl hook" );
		SetStatus( "yt-dlp: " + lastError, true );
		loadDirect( true );
	} );
}

// ---------------------------------------------------------------------------
// Control
// ---------------------------------------------------------------------------
void Player::Open( const std::string& url, int maxHeight )
{
	{
		std::lock_guard< std::mutex > lock( stateMutex );
		state.url       = url;
		state.maxHeight = maxHeight;
	}
	uint64_t gen = ++generation;
	if( !IsRunning() )
		return;// Startup() will open it
	if( Trim( url ).empty() )
	{
		SetStatus( "Cola um link do YouTube no parâmetro URL (ou copia-o e carrega em Paste URL)", false );
		StopJob( resolveJob );
		Post( [ this ]( mpv_handle* h ) { Command( h, { "stop" } ); } );
		return;
	}
	StartResolve( gen, url, maxHeight );
}

void Player::Reload()
{
	std::string url;
	int maxHeight;
	{
		std::lock_guard< std::mutex > lock( stateMutex );
		url       = state.url;
		maxHeight = state.maxHeight;
	}
	Open( url, maxHeight );
}

void Player::SetPaused( bool paused )
{
	{
		std::lock_guard< std::mutex > lock( stateMutex );
		state.paused = paused;
	}
	Post( [ this, paused ]( mpv_handle* h ) { SetProp( h, "pause", paused ? "yes" : "no" ); } );
}

void Player::SetLoop( bool loop )
{
	{
		std::lock_guard< std::mutex > lock( stateMutex );
		state.loop = loop;
	}
	Post( [ this, loop ]( mpv_handle* h ) { SetProp( h, "loop-file", loop ? "inf" : "no" ); } );
}

void Player::SetSpeed( double speed )
{
	{
		std::lock_guard< std::mutex > lock( stateMutex );
		state.speed = speed;
	}
	Post( [ this, speed ]( mpv_handle* h ) { SetProp( h, "speed", FormatDouble( speed ) ); } );
}

void Player::SetVolume( double volume01 )
{
	double v = std::max( 0.0, std::min( 1.0, volume01 ) ) * 100.0;
	{
		std::lock_guard< std::mutex > lock( stateMutex );
		state.volume = v;
	}
	Post( [ this, v ]( mpv_handle* h ) { SetProp( h, "volume", FormatDouble( v ) ); } );
}

void Player::SetMute( bool mute )
{
	{
		std::lock_guard< std::mutex > lock( stateMutex );
		state.mute = mute;
	}
	Post( [ this, mute ]( mpv_handle* h ) { SetProp( h, "mute", mute ? "yes" : "no" ); } );
}

void Player::SeekPercent( double percent )
{
	std::string pct = FormatDouble( std::max( 0.0, std::min( 100.0, percent ) ) );
	Post( [ this, pct ]( mpv_handle* h ) { Command( h, { "seek", pct.c_str(), "absolute-percent" } ); } );
}

void Player::Restart()
{
	Post( [ this ]( mpv_handle* h ) { Command( h, { "seek", "0", "absolute" } ); } );
}

void Player::SetFit( FitMode mode )
{
	{
		std::lock_guard< std::mutex > lock( stateMutex );
		state.fit = mode;
	}
	Post( [ this, mode ]( mpv_handle* h ) { ApplyFit( h, mode ); } );
}

void Player::SetHwDecode( HwDecode mode )
{
	{
		std::lock_guard< std::mutex > lock( stateMutex );
		state.hwdecode = mode;
	}
	Post( [ this, mode ]( mpv_handle* h ) { SetProp( h, "hwdec", HwDecodeValue( mode ) ); } );
}

void Player::SetCompatibleRender( bool on )
{
	{
		std::lock_guard< std::mutex > lock( stateMutex );
		state.compatible = on;
	}
	Post( [ this, on ]( mpv_handle* h ) { SetProp( h, "gpu-dumb-mode", on ? "yes" : "no" ); } );
}

void Player::SetCookiesBrowser( const std::string& browser )
{
	std::string url;
	int maxHeight;
	{
		std::lock_guard< std::mutex > lock( stateMutex );
		if( state.cookiesBrowser == browser )
			return;
		state.cookiesBrowser = browser;
		url                  = state.url;
		maxHeight            = state.maxHeight;
	}
	if( !Trim( url ).empty() )
		Open( url, maxHeight );
}

void Player::UpdateYtDlp()
{
	StopJob( updateJob );
	updateJob.thread = std::thread( [ this ]() {
		std::string ytdlp = FindYtDlp();
		if( ytdlp.empty() )
		{
			Log( "Update yt-dlp: yt-dlp not found" );
			return;
		}
		ClearQuarantine( ytdlp );
		auto process = std::make_shared< ChildProcess >();
		{
			std::lock_guard< std::mutex > lock( updateJob.mutex );
			updateJob.process = process;
		}
		std::string err, output;
		if( !process->Start( { ytdlp, "-U" }, err ) )
		{
			LogF( "Update yt-dlp: %s", err.c_str() );
			return;
		}
		int code = process->ReadAllAndWait( output, 180 );
		LogF( "Update yt-dlp (exit %d):\n%s", code, output.c_str() );
	} );
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------
bool Player::Render( unsigned int fbo, int width, int height, bool flipY, bool force )
{
	if( !renderContext )
		return false;
	uint64_t flags = mpv->mpv_render_context_update( renderContext );
	if( !( flags & MPV_RENDER_UPDATE_FRAME ) && !force )
		return false;

	mpv_opengl_fbo target{ (int)fbo, width, height, 0 };
	int flip  = flipY ? 1 : 0;
	int block = 0;
	mpv_render_param params[] = {
		{ MPV_RENDER_PARAM_OPENGL_FBO, &target },
		{ MPV_RENDER_PARAM_FLIP_Y, &flip },
		{ MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block },
		{ MPV_RENDER_PARAM_INVALID, nullptr },
	};
	int rc = mpv->mpv_render_context_render( renderContext, params );
	return rc >= 0;
}

}// namespace yta
