#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "MpvApi.h"

namespace yta
{
class ChildProcess;

enum class FitMode
{
	Fit     = 0,// letterbox / pillarbox
	Fill    = 1,// crop to fill
	Stretch = 2,// ignore aspect ratio
};

enum class HwDecode
{
	Off      = 0,
	AutoCopy = 1,// hardware decode, copy frames back (most compatible)
	Auto     = 2,// hardware decode with zero-copy interop when possible
};

/// One mpv instance rendering into an OpenGL FBO.
///
/// Threading rules (from mpv/render.h): the thread that renders must never
/// block on libmpv client calls. So every mpv_command / mpv_set_property is
/// executed on a private worker thread; the GL thread only calls the
/// mpv_render_* functions.
class Player
{
public:
	Player();
	~Player();

	/// Must be called on the GL thread with the host context current.
	bool Startup( std::string& error );
	/// Must be called on the GL thread with the host context current.
	void Shutdown();
	bool IsRunning() const
	{
		return renderContext != nullptr;
	}

	// -- control (any thread) ------------------------------------------------
	/// Resolves `url` with yt-dlp (unless it is a direct media link) and plays it.
	/// maxHeight == 0 means best available quality.
	void Open( const std::string& url, int maxHeight );
	void Reload();
	void SetPaused( bool paused );
	void SetLoop( bool loop );
	void SetSpeed( double speed );
	void SetVolume( double volume01 );
	void SetMute( bool mute );
	void SeekPercent( double percent );
	void Restart();
	void SetFit( FitMode mode );
	void SetHwDecode( HwDecode mode );
	/// Simple single-pass renderer (mpv gpu-dumb-mode): lighter, and works around
	/// drivers that show black frames with the full pipeline.
	void SetCompatibleRender( bool on );
	/// Browser whose cookies yt-dlp uses ("" = none): chrome, firefox, safari, edge, brave.
	/// Re-resolves the current link.
	void SetCookiesBrowser( const std::string& browser );
	void UpdateYtDlp();

	/// Short user-facing status ("" when playing normally). Thread-safe.
	/// `isError` tells whether it should be shown as an error.
	std::string GetStatus( bool& isError, uint64_t& version ) const;

	// -- rendering (GL thread) ----------------------------------------------
	/// Renders into `fbo` if mpv has a new frame (or if `force` is set).
	/// Returns true when something was drawn. GL state is NOT restored.
	bool Render( unsigned int fbo, int width, int height, bool flipY, bool force );

private:
	struct State
	{
		std::string url;
		int maxHeight     = 1080;
		bool paused       = false;
		bool loop         = true;
		double speed      = 1.0;
		double volume     = 100.0;
		bool mute         = false;
		FitMode fit       = FitMode::Fit;
		HwDecode hwdecode = HwDecode::AutoCopy;
		bool compatible   = false;
		std::string cookiesBrowser;
	};

	struct BackgroundJob
	{
		std::thread thread;
		std::shared_ptr< ChildProcess > process;
		std::mutex mutex;// guards `process`
	};

	void SetStatus( const std::string& text, bool isError );
	void Post( std::function< void( mpv_handle* ) > fn );
	void WorkerLoop();
	void HandleEvent( mpv_event* ev );

	void StartResolve( uint64_t generation, std::string url, int maxHeight );
	void StopJob( BackgroundJob& job );

	// executed on the worker thread
	void ApplyAll( mpv_handle* h );
	void ApplyFit( mpv_handle* h, FitMode mode );
	void LoadOnWorker( mpv_handle* h, uint64_t generation, const std::string& video, const std::string& audio,
	                   bool useYtdlHook );
	void SetProp( mpv_handle* h, const char* name, const std::string& value );
	void Command( mpv_handle* h, std::initializer_list< const char* > args );

	const MpvApi* mpv                   = nullptr;
	mpv_handle* handle                  = nullptr;
	mpv_render_context* renderContext   = nullptr;

	std::mutex stateMutex;
	State state;

	std::thread worker;
	std::atomic< bool > stopWorker{ false };
	std::mutex queueMutex;
	std::deque< std::function< void( mpv_handle* ) > > queue;

	mutable std::mutex statusMutex;
	std::string statusText;
	bool statusIsError     = false;
	uint64_t statusVersion = 0;

	std::atomic< uint64_t > generation{ 0 };
	BackgroundJob resolveJob;
	BackgroundJob updateJob;
};

}// namespace yta
