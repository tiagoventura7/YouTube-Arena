#include "Platform.h"

#include <cerrno>
#include <clocale>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <thread>

#if defined( _WIN32 )
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <windows.h>
#else
#	include <dlfcn.h>
#	include <fcntl.h>
#	include <poll.h>
#	include <signal.h>
#	include <spawn.h>
#	include <sys/stat.h>
#	include <sys/wait.h>
#	include <dirent.h>
#	include <pwd.h>
#	include <unistd.h>
#	if defined( __APPLE__ )
#		include <sys/xattr.h>
#	endif
extern char** environ;
#endif

namespace yta
{
// ===========================================================================
// String helpers (Windows wide <-> UTF-8)
// ===========================================================================
#if defined( _WIN32 )
static std::wstring Widen( const std::string& s )
{
	if( s.empty() )
		return std::wstring();
	int n = MultiByteToWideChar( CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0 );
	std::wstring w( n, L'\0' );
	MultiByteToWideChar( CP_UTF8, 0, s.data(), (int)s.size(), &w[ 0 ], n );
	return w;
}
static std::string Narrow( const std::wstring& w )
{
	if( w.empty() )
		return std::string();
	int n = WideCharToMultiByte( CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr );
	std::string s( n, '\0' );
	WideCharToMultiByte( CP_UTF8, 0, w.data(), (int)w.size(), &s[ 0 ], n, nullptr, nullptr );
	return s;
}
#endif

static const char kSep =
#if defined( _WIN32 )
	'\\';
#else
	'/';
#endif

static std::string Join( const std::string& a, const std::string& b )
{
	if( a.empty() )
		return b;
	if( a.back() == '/' || a.back() == '\\' )
		return a + b;
	return a + kSep + b;
}

static std::string ParentDir( const std::string& path )
{
	size_t pos = path.find_last_of( "/\\" );
	return pos == std::string::npos ? std::string() : path.substr( 0, pos );
}

// ===========================================================================
// Paths
// ===========================================================================
static void AnchorFunction()
{
}

/// Full path of the binary that contains this code (the plugin itself).
static std::string ModulePath()
{
#if defined( _WIN32 )
	HMODULE module = nullptr;
	GetModuleHandleExW( GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
	                    (LPCWSTR)&AnchorFunction, &module );
	wchar_t buffer[ 32768 ];
	DWORD len = GetModuleFileNameW( module, buffer, 32768 );
	return Narrow( std::wstring( buffer, len ) );
#else
	Dl_info info;
	if( dladdr( (void*)&AnchorFunction, &info ) && info.dli_fname )
		return info.dli_fname;
	return std::string();
#endif
}

std::string PluginPath()
{
	return ModulePath();
}

void ClearQuarantine( const std::string& path )
{
#if defined( __APPLE__ )
	removexattr( path.c_str(), "com.apple.quarantine", XATTR_NOFOLLOW );
#else
	(void)path;
#endif
}

void ClearQuarantineInDir( const std::string& dir )
{
#if defined( __APPLE__ )
	DIR* d = opendir( dir.c_str() );
	if( !d )
		return;
	while( dirent* e = readdir( d ) )
	{
		if( e->d_name[ 0 ] == '.' )
			continue;
		ClearQuarantine( dir + "/" + e->d_name );
	}
	closedir( d );
#else
	(void)dir;
#endif
}

static std::string HomeDir()
{
#if defined( _WIN32 )
	return GetEnv( "USERPROFILE" );
#else
	std::string home = GetEnv( "HOME" );
	if( home.empty() )
	{
		if( passwd* pw = getpwuid( getuid() ) )
			if( pw->pw_dir )
				home = pw->pw_dir;
	}
	return home;
#endif
}

bool FileExists( const std::string& path )
{
	if( path.empty() )
		return false;
#if defined( _WIN32 )
	DWORD attr = GetFileAttributesW( Widen( path ).c_str() );
	return attr != INVALID_FILE_ATTRIBUTES && !( attr & FILE_ATTRIBUTE_DIRECTORY );
#else
	struct stat st;
	return stat( path.c_str(), &st ) == 0 && S_ISREG( st.st_mode );
#endif
}

std::string GetEnv( const char* name )
{
#if defined( _WIN32 )
	wchar_t buffer[ 32768 ];
	DWORD len = GetEnvironmentVariableW( Widen( name ).c_str(), buffer, 32768 );
	if( len == 0 || len >= 32768 )
		return std::string();
	return Narrow( std::wstring( buffer, len ) );
#else
	const char* v = getenv( name );
	return v ? std::string( v ) : std::string();
#endif
}

std::string HelpersDir()
{
	std::string module = ModulePath();
#if defined( _WIN32 )
	// C:\...\Extra Effects\YouTubeArena.dll -> C:\...\Extra Effects\YouTubeArena
	return Join( ParentDir( module ), "YouTubeArena" );
#elif defined( __APPLE__ )
	// .../YouTubeArena.bundle/Contents/MacOS/YouTubeArena -> .../Contents/Resources
	return Join( ParentDir( ParentDir( module ) ), "Resources" );
#else
	return Join( ParentDir( module ), "YouTubeArena" );
#endif
}

static std::string FirstExisting( const std::vector< std::string >& candidates )
{
	for( const auto& c : candidates )
		if( FileExists( c ) )
			return c;
	return std::string();
}

std::vector< std::string > LibMpvCandidates()
{
	std::vector< std::string > c;
	std::string env = GetEnv( "YTARENA_LIBMPV" );
	if( !env.empty() )
		c.push_back( env );
	std::string dir = HelpersDir();
#if defined( _WIN32 )
	// Renamed copy first: a unique file name cannot clash with a libmpv-2.dll
	// that some other plugin may already have loaded into the Resolume process.
	c.push_back( Join( dir, "YouTubeArena-mpv.dll" ) );
	c.push_back( Join( dir, "libmpv-2.dll" ) );
	c.push_back( Join( dir, "mpv-2.dll" ) );
#elif defined( __APPLE__ )
	std::string contents = ParentDir( dir );
	c.push_back( Join( Join( contents, "Frameworks" ), "libmpv.2.dylib" ) );
	c.push_back( Join( dir, "libmpv.2.dylib" ) );
	c.push_back( "/opt/homebrew/lib/libmpv.2.dylib" );
	c.push_back( "/opt/homebrew/lib/libmpv.dylib" );
	c.push_back( "/usr/local/lib/libmpv.2.dylib" );
	c.push_back( "/usr/local/lib/libmpv.dylib" );
	c.push_back( "/opt/local/lib/libmpv.2.dylib" );
	c.push_back( "/Applications/IINA.app/Contents/Frameworks/libmpv.2.dylib" );
	c.push_back( "/Applications/IINA.app/Contents/Frameworks/libmpv.dylib" );
#else
	c.push_back( Join( dir, "libmpv.so.2" ) );
	c.push_back( "libmpv.so.2" );
	c.push_back( "libmpv.so" );
#endif
	return c;
}

std::vector< std::string > FindYtDlpCandidates()
{
	std::vector< std::string > c;
	std::string env = GetEnv( "YTARENA_YTDLP" );
	if( !env.empty() )
		c.push_back( env );
	std::string dir = HelpersDir();
#if defined( _WIN32 )
	c.push_back( Join( dir, "yt-dlp.exe" ) );
#elif defined( __APPLE__ )
	c.push_back( Join( dir, "yt-dlp" ) );
	c.push_back( Join( dir, "yt-dlp_macos" ) );
	c.push_back( "/opt/homebrew/bin/yt-dlp" );
	c.push_back( "/usr/local/bin/yt-dlp" );
	c.push_back( "/opt/local/bin/yt-dlp" );
#else
	c.push_back( Join( dir, "yt-dlp" ) );
	c.push_back( "/usr/local/bin/yt-dlp" );
	c.push_back( "/usr/bin/yt-dlp" );
#endif
	std::vector< std::string > existing;
	for( const auto& p : c )
		if( FileExists( p ) )
			existing.push_back( p );
	return existing;
}

std::string FindYtDlp()
{
	auto c = FindYtDlpCandidates();
	return c.empty() ? std::string() : c.front();
}

std::string FindDeno()
{
	std::vector< std::string > c;
	std::string env = GetEnv( "YTARENA_DENO" );
	if( !env.empty() )
		c.push_back( env );
	std::string dir = HelpersDir();
#if defined( _WIN32 )
	c.push_back( Join( dir, "deno.exe" ) );
	std::string profile = HomeDir();
	if( !profile.empty() )
		c.push_back( profile + "\\.deno\\bin\\deno.exe" );
#else
#	if !defined( __APPLE__ ) || defined( __arm64__ ) || defined( __aarch64__ )
	// The deno shipped in the macOS bundle is arm64-only; Intel Macs use Homebrew's.
	c.push_back( Join( dir, "deno" ) );
#	endif
	c.push_back( "/opt/homebrew/bin/deno" );
	c.push_back( "/usr/local/bin/deno" );
	std::string home = HomeDir();
	if( !home.empty() )
		c.push_back( home + "/.deno/bin/deno" );
#endif
	return FirstExisting( c );
}

// ===========================================================================
// Logging
// ===========================================================================
static std::string TempDir()
{
#if defined( _WIN32 )
	wchar_t buffer[ MAX_PATH + 1 ];
	DWORD len = GetTempPathW( MAX_PATH + 1, buffer );
	return Narrow( std::wstring( buffer, len ) );
#else
	return "/tmp";
#endif
}

static std::string& ActiveLogPath()
{
	static std::string path;
	return path;
}

std::string LogFilePath()
{
	std::string& active = ActiveLogPath();
	if( !active.empty() )
		return active;
#if defined( __APPLE__ )
	return HomeDir() + "/Library/Logs/YouTubeArena.log";
#else
	return Join( TempDir(), "YouTubeArena.log" );
#endif
}

std::string LogFilePathForDisplay()
{
	std::string path = LogFilePath();
#if defined( __APPLE__ )
	std::string home = HomeDir();
	if( !home.empty() && path.compare( 0, home.size(), home ) == 0 )
		return "~" + path.substr( home.size() );
#endif
	return path;
}

static std::mutex& LogMutex()
{
	static std::mutex m;
	return m;
}

static FILE* OpenFile( const std::string& path, const char* mode )
{
#if defined( _WIN32 )
	return _wfopen( Widen( path ).c_str(), Widen( mode ).c_str() );
#else
	return fopen( path.c_str(), mode );
#endif
}

static FILE* OpenLogFile()
{
	static bool firstOpen = true;
	// Start a fresh log for every Resolume session.
	const char* mode = firstOpen ? "w" : "a";
	firstOpen        = false;
	FILE* f          = OpenFile( LogFilePath(), mode );
	if( !f && ActiveLogPath().empty() )
	{
		// Preferred location not writable: fall back to the temp folder.
		ActiveLogPath() = Join( TempDir(), "YouTubeArena.log" );
		f               = OpenFile( ActiveLogPath(), mode );
	}
	return f;
}

void Log( const std::string& msg )
{
	std::lock_guard< std::mutex > lock( LogMutex() );
	FILE* f = OpenLogFile();
	if( !f )
		return;
	char stamp[ 32 ];
	std::time_t now = std::time( nullptr );
	std::tm tmNow;
#if defined( _WIN32 )
	localtime_s( &tmNow, &now );
#else
	localtime_r( &now, &tmNow );
#endif
	std::strftime( stamp, sizeof( stamp ), "%Y-%m-%d %H:%M:%S", &tmNow );
	std::fprintf( f, "[%s] %s\n", stamp, msg.c_str() );
	std::fclose( f );
}

void LogF( const char* fmt, ... )
{
	char buffer[ 4096 ];
	va_list args;
	va_start( args, fmt );
	std::vsnprintf( buffer, sizeof( buffer ), fmt, args );
	va_end( args );
	Log( buffer );
}

// ===========================================================================
// Locale
// ===========================================================================
std::string EnsureCNumericLocale()
{
	std::string report;
	auto fix = [ &report ]( const char* who, char* ( *setloc )( int, const char* ) ) {
		const char* before = setloc( LC_NUMERIC, nullptr );
		std::string was    = before ? before : "(null)";
		if( was == "C" || was == "C.UTF-8" )
		{
			report += std::string( who ) + "=C ";
			return;
		}
		setloc( LC_NUMERIC, "C" );
		const char* after = setloc( LC_NUMERIC, nullptr );
		report += std::string( who ) + ": " + was + " -> " + ( after ? after : "(null)" ) + " ";
	};
	fix( "plugin", &std::setlocale );
#if defined( _WIN32 )
	typedef char* ( __cdecl * SetLocaleFn )( int, const char* );
	for( const wchar_t* dll : { L"ucrtbase.dll", L"msvcrt.dll" } )
	{
		HMODULE h = GetModuleHandleW( dll );// only CRTs that are already loaded
		if( !h )
			continue;
		if( auto fn = (SetLocaleFn)GetProcAddress( h, "setlocale" ) )
			fix( Narrow( dll ).c_str(), fn );
	}
#endif
	return report;
}

// ===========================================================================
// Clipboard
// ===========================================================================
std::string ReadClipboardText()
{
#if defined( _WIN32 )
	std::string text;
	for( int attempt = 0; attempt < 5 && !OpenClipboard( nullptr ); ++attempt )
		Sleep( 10 );// another app may hold it for a moment
	if( HANDLE h = GetClipboardData( CF_UNICODETEXT ) )
	{
		if( const wchar_t* w = (const wchar_t*)GlobalLock( h ) )
		{
			text = Narrow( w );
			GlobalUnlock( h );
		}
	}
	CloseClipboard();
	return text;
#elif defined( __APPLE__ )
	ChildProcess p;
	std::string err, out;
	if( !p.Start( { "/usr/bin/pbpaste" }, err ) )
		return std::string();
	p.ReadAllAndWait( out, 5 );
	return out;
#else
	return std::string();
#endif
}

// ===========================================================================
// OpenGL proc address
// ===========================================================================
void* GetGLProcAddress( void* /*ctx*/, const char* name )
{
#if defined( _WIN32 )
	void* p = (void*)wglGetProcAddress( name );
	if( p == nullptr || p == (void*)1 || p == (void*)2 || p == (void*)3 || p == (void*)-1 )
	{
		static HMODULE gl = LoadLibraryW( L"opengl32.dll" );
		p                 = gl ? (void*)GetProcAddress( gl, name ) : nullptr;
	}
	return p;
#elif defined( __APPLE__ )
	static void* gl = dlopen( "/System/Library/Frameworks/OpenGL.framework/OpenGL", RTLD_LAZY | RTLD_LOCAL );
	return gl ? dlsym( gl, name ) : nullptr;
#else
	return dlsym( RTLD_DEFAULT, name );
#endif
}

// ===========================================================================
// Dynamic libraries
// ===========================================================================
void* LoadDynamicLibrary( const std::string& path, std::string& error )
{
#if defined( _WIN32 )
	// LOAD_WITH_ALTERED_SEARCH_PATH lets libmpv find any dependency that sits
	// in its own folder.
	HMODULE h = LoadLibraryExW( Widen( path ).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH );
	if( !h )
		error = "LoadLibrary error " + std::to_string( GetLastError() );
	return (void*)h;
#else
	void* h = dlopen( path.c_str(), RTLD_NOW | RTLD_LOCAL );
	if( !h )
	{
		const char* e = dlerror();
		error         = e ? e : "dlopen failed";
	}
	return h;
#endif
}

void* GetLibrarySymbol( void* lib, const char* name )
{
#if defined( _WIN32 )
	return (void*)GetProcAddress( (HMODULE)lib, name );
#else
	return dlsym( lib, name );
#endif
}

// ===========================================================================
// Child process
// ===========================================================================
#if defined( _WIN32 )
// Quote one argument following the rules of CommandLineToArgvW / the MSVC CRT.
static std::wstring QuoteArg( const std::wstring& arg )
{
	if( !arg.empty() && arg.find_first_of( L" \t\n\v\"" ) == std::wstring::npos )
		return arg;
	std::wstring out = L"\"";
	for( auto it = arg.begin();; ++it )
	{
		size_t backslashes = 0;
		while( it != arg.end() && *it == L'\\' )
		{
			++it;
			++backslashes;
		}
		if( it == arg.end() )
		{
			out.append( backslashes * 2, L'\\' );
			break;
		}
		else if( *it == L'"' )
		{
			out.append( backslashes * 2 + 1, L'\\' );
			out.push_back( *it );
		}
		else
		{
			out.append( backslashes, L'\\' );
			out.push_back( *it );
		}
	}
	out.push_back( L'"' );
	return out;
}

struct ChildProcess::Impl
{
	std::mutex mutex;
	HANDLE process = nullptr;
	HANDLE job     = nullptr;
	HANDLE readEnd = nullptr;
	bool killed    = false;
};

ChildProcess::ChildProcess() :
	impl( new Impl )
{
}

ChildProcess::~ChildProcess()
{
	Kill();
	if( impl->readEnd )
		CloseHandle( impl->readEnd );
	if( impl->process )
		CloseHandle( impl->process );
	if( impl->job )
		CloseHandle( impl->job );
}

bool ChildProcess::Start( const std::vector< std::string >& args, std::string& error )
{
	if( args.empty() )
	{
		error = "no command";
		return false;
	}

	SECURITY_ATTRIBUTES sa = { sizeof( sa ), nullptr, TRUE };
	HANDLE readEnd = nullptr, writeEnd = nullptr;
	if( !CreatePipe( &readEnd, &writeEnd, &sa, 0 ) )
	{
		error = "CreatePipe failed";
		return false;
	}
	SetHandleInformation( readEnd, HANDLE_FLAG_INHERIT, 0 );

	std::wstring cmdLine;
	for( size_t i = 0; i < args.size(); ++i )
	{
		if( i )
			cmdLine += L' ';
		cmdLine += QuoteArg( Widen( args[ i ] ) );
	}

	STARTUPINFOW si = {};
	si.cb           = sizeof( si );
	si.dwFlags      = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
	si.wShowWindow  = SW_HIDE;
	si.hStdInput    = nullptr;
	si.hStdOutput   = writeEnd;
	si.hStdError    = writeEnd;

	PROCESS_INFORMATION pi = {};
	std::wstring app       = Widen( args[ 0 ] );
	std::vector< wchar_t > mutableCmd( cmdLine.begin(), cmdLine.end() );
	mutableCmd.push_back( 0 );

	BOOL ok = CreateProcessW( app.c_str(), mutableCmd.data(), nullptr, nullptr, TRUE,
	                          CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &si, &pi );
	CloseHandle( writeEnd );
	if( !ok )
	{
		error = "CreateProcess failed (" + std::to_string( GetLastError() ) + ")";
		CloseHandle( readEnd );
		return false;
	}

	// Put yt-dlp (and the deno process it spawns) into a job so that Kill()
	// takes the whole tree down.
	HANDLE job = CreateJobObjectW( nullptr, nullptr );
	if( job )
	{
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION info = {};
		info.BasicLimitInformation.LimitFlags     = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		SetInformationJobObject( job, JobObjectExtendedLimitInformation, &info, sizeof( info ) );
		AssignProcessToJobObject( job, pi.hProcess );
	}
	ResumeThread( pi.hThread );
	CloseHandle( pi.hThread );

	std::lock_guard< std::mutex > lock( impl->mutex );
	impl->process = pi.hProcess;
	impl->job     = job;
	impl->readEnd = readEnd;
	if( impl->killed )
	{
		if( job )
			TerminateJobObject( job, 1 );
		TerminateProcess( pi.hProcess, 1 );
	}
	return true;
}

int ChildProcess::ReadAllAndWait( std::string& output, int timeoutSeconds )
{
	auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds( timeoutSeconds );
	char buffer[ 4096 ];
	for( ;; )
	{
		DWORD available = 0;
		if( !PeekNamedPipe( impl->readEnd, nullptr, 0, nullptr, &available, nullptr ) )
			break;// broken pipe: child closed its end
		if( available > 0 )
		{
			DWORD got = 0;
			if( !ReadFile( impl->readEnd, buffer, sizeof( buffer ), &got, nullptr ) || got == 0 )
				break;
			output.append( buffer, got );
			continue;
		}
		if( WaitForSingleObject( impl->process, 0 ) == WAIT_OBJECT_0 )
		{
			// drain anything left
			while( PeekNamedPipe( impl->readEnd, nullptr, 0, nullptr, &available, nullptr ) && available > 0 )
			{
				DWORD got = 0;
				if( !ReadFile( impl->readEnd, buffer, sizeof( buffer ), &got, nullptr ) || got == 0 )
					break;
				output.append( buffer, got );
			}
			break;
		}
		if( std::chrono::steady_clock::now() > deadline )
		{
			Kill();
			return -1;
		}
		std::this_thread::sleep_for( std::chrono::milliseconds( 20 ) );
	}
	WaitForSingleObject( impl->process, 5000 );
	DWORD code = (DWORD)-1;
	GetExitCodeProcess( impl->process, &code );
	{
		std::lock_guard< std::mutex > lock( impl->mutex );
		if( impl->killed )
			return -1;
	}
	return (int)code;
}

void ChildProcess::Kill()
{
	std::lock_guard< std::mutex > lock( impl->mutex );
	impl->killed = true;
	if( impl->job )
		TerminateJobObject( impl->job, 1 );
	if( impl->process )
		TerminateProcess( impl->process, 1 );
}

#else// POSIX ---------------------------------------------------------------

struct ChildProcess::Impl
{
	std::mutex mutex;
	pid_t pid   = -1;
	int readFd  = -1;
	bool killed = false;
	bool reaped = false;
};

ChildProcess::ChildProcess() :
	impl( new Impl )
{
}

ChildProcess::~ChildProcess()
{
	Kill();
	if( impl->pid > 0 && !impl->reaped )
		waitpid( impl->pid, nullptr, 0 );
	if( impl->readFd >= 0 )
		close( impl->readFd );
}

bool ChildProcess::Start( const std::vector< std::string >& args, std::string& error )
{
	if( args.empty() )
	{
		error = "no command";
		return false;
	}
	int fds[ 2 ];
	if( pipe( fds ) != 0 )
	{
		error = "pipe failed";
		return false;
	}
	fcntl( fds[ 0 ], F_SETFD, FD_CLOEXEC );

	posix_spawn_file_actions_t actions;
	posix_spawn_file_actions_init( &actions );
	posix_spawn_file_actions_addopen( &actions, 0, "/dev/null", O_RDONLY, 0 );
	posix_spawn_file_actions_adddup2( &actions, fds[ 1 ], 1 );
	posix_spawn_file_actions_adddup2( &actions, fds[ 1 ], 2 );
	posix_spawn_file_actions_addclose( &actions, fds[ 1 ] );

	posix_spawnattr_t attr;
	posix_spawnattr_init( &attr );
	// Own process group so Kill() also stops grandchildren (deno).
	posix_spawnattr_setflags( &attr, POSIX_SPAWN_SETPGROUP );
	posix_spawnattr_setpgroup( &attr, 0 );

	std::vector< char* > argv;
	for( const auto& a : args )
		argv.push_back( const_cast< char* >( a.c_str() ) );
	argv.push_back( nullptr );

	pid_t pid = -1;
	int rc    = posix_spawn( &pid, args[ 0 ].c_str(), &actions, &attr, argv.data(), environ );
	posix_spawn_file_actions_destroy( &actions );
	posix_spawnattr_destroy( &attr );
	close( fds[ 1 ] );
	if( rc != 0 )
	{
		close( fds[ 0 ] );
		error = "posix_spawn failed (" + std::to_string( rc ) + ")";
		return false;
	}

	std::lock_guard< std::mutex > lock( impl->mutex );
	impl->pid    = pid;
	impl->readFd = fds[ 0 ];
	if( impl->killed )
		kill( -pid, SIGKILL );
	return true;
}

int ChildProcess::ReadAllAndWait( std::string& output, int timeoutSeconds )
{
	auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds( timeoutSeconds );
	char buffer[ 4096 ];
	for( ;; )
	{
		struct pollfd p = { impl->readFd, POLLIN, 0 };
		int r           = poll( &p, 1, 100 );
		if( r > 0 )
		{
			ssize_t got = read( impl->readFd, buffer, sizeof( buffer ) );
			if( got <= 0 )
				break;// EOF
			output.append( buffer, (size_t)got );
		}
		else if( r < 0 && errno != EINTR )
			break;
		if( std::chrono::steady_clock::now() > deadline )
		{
			Kill();
			break;
		}
	}
	int status = 0;
	waitpid( impl->pid, &status, 0 );
	impl->reaped = true;
	{
		std::lock_guard< std::mutex > lock( impl->mutex );
		if( impl->killed )
			return -1;
	}
	return WIFEXITED( status ) ? WEXITSTATUS( status ) : -1;
}

void ChildProcess::Kill()
{
	std::lock_guard< std::mutex > lock( impl->mutex );
	impl->killed = true;
	if( impl->pid > 0 && !impl->reaped )
		kill( -impl->pid, SIGKILL );
}
#endif

}// namespace yta
