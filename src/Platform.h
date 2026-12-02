#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace yta
{
// ---------------------------------------------------------------------------
// Paths / tool discovery
// ---------------------------------------------------------------------------

/// Folder that holds the bundled helpers:
///   Windows: <folder of YouTubeArena.dll>\YouTubeArena (subfolder)
///   macOS:   YouTubeArena.bundle/Contents/Resources/
std::string HelpersDir();

/// Candidate locations for libmpv, in search order.
std::vector< std::string > LibMpvCandidates();
/// Existing yt-dlp executables, in order of preference.
std::vector< std::string > FindYtDlpCandidates();
/// First existing yt-dlp executable (or empty).
std::string FindYtDlp();
/// First existing deno executable (or empty). Used as yt-dlp's JS runtime.
std::string FindDeno();

bool FileExists( const std::string& path );
/// macOS: removes the com.apple.quarantine attribute (no-op elsewhere), so
/// helpers shipped inside a downloaded zip are allowed to run / load.
void ClearQuarantine( const std::string& path );
/// macOS: ClearQuarantine on every file directly inside `dir`.
void ClearQuarantineInDir( const std::string& dir );
/// Full path of the plugin binary itself.
std::string PluginPath();
std::string GetEnv( const char* name );

// ---------------------------------------------------------------------------
// Logging (file + Resolume log)
// ---------------------------------------------------------------------------
/// Log file: %TEMP%\YouTubeArena.log  /  ~/Library/Logs/YouTubeArena.log
/// (falls back to the temp folder if that cannot be written).
std::string LogFilePath();
/// Short, user-facing form of LogFilePath() (uses ~ on macOS).
std::string LogFilePathForDisplay();
void Log( const std::string& msg );
void LogF( const char* fmt, ... );

/// libmpv refuses to start unless LC_NUMERIC is "C" (it parses numbers with
/// strtod). Hosts running in e.g. a Portuguese locale use a decimal comma, so
/// switch LC_NUMERIC to "C" in every C runtime loaded in the process (on
/// Windows libmpv uses ucrtbase/msvcrt, not our static CRT).
/// Returns a description of what was changed, for the log.
std::string EnsureCNumericLocale();

/// Text currently on the system clipboard (UTF-8), or "" if none.
std::string ReadClipboardText();

// ---------------------------------------------------------------------------
// OpenGL
// ---------------------------------------------------------------------------
/// Function suitable for mpv_opengl_init_params::get_proc_address.
void* GetGLProcAddress( void* ctx, const char* name );

// ---------------------------------------------------------------------------
// Dynamic libraries
// ---------------------------------------------------------------------------
void* LoadDynamicLibrary( const std::string& path, std::string& error );
void* GetLibrarySymbol( void* lib, const char* name );

// ---------------------------------------------------------------------------
// Child processes (used to run yt-dlp)
// ---------------------------------------------------------------------------
/// A running child process that can be killed from another thread.
class ChildProcess
{
public:
	ChildProcess();
	~ChildProcess();
	ChildProcess( const ChildProcess& ) = delete;
	ChildProcess& operator=( const ChildProcess& ) = delete;

	/// Starts `args[0]` with the given arguments. stdout and stderr are merged.
	bool Start( const std::vector< std::string >& args, std::string& error );
	/// Reads all output until the process exits (or is killed / times out).
	/// Returns the exit code, or -1 on failure/kill/timeout.
	int ReadAllAndWait( std::string& output, int timeoutSeconds );
	/// Thread-safe. Terminates the process if it is still running.
	void Kill();

private:
	struct Impl;
	std::unique_ptr< Impl > impl;
};

}// namespace yta
