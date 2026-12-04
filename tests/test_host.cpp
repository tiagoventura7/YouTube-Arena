// Minimal FFGL host used to smoke-test the plugin without Resolume.
//
//   test_host <plugin binary> <url or file> <seconds> <out.ppm> [expect-red-over-blue]
//
// Creates an offscreen OpenGL 4.1 core context (CGL on macOS, EGL on Linux),
// loads the plugin, sets the URL, renders frames at ~30 fps for <seconds>
// (or until a real video frame shows up, when no expectation is given),
// writes the last frame to <out.ppm> and prints some pixel statistics.
//
// Exit code 0 = a video frame was rendered (and matched the expectation).
#include <algorithm>
#include <chrono>
#include <clocale>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <thread>
#include <vector>

#if defined( __APPLE__ )
#	define GL_SILENCE_DEPRECATION
#	include <OpenGL/OpenGL.h>
#	include <OpenGL/gl3.h>
#else
#	include <EGL/egl.h>
#	include <GL/glew.h>
#endif

union FFMixed
{
	uint32_t UIntValue;
	void* PointerValue;
};
typedef FFMixed ( *PlugMain )( uint32_t, FFMixed, void* );
struct Viewport
{
	GLuint x, y, w, h;
};
struct SetParam
{
	uint32_t index;
	FFMixed value;
};
struct ProcessGL
{
	uint32_t numInputTextures;
	void** inputTextures;
	GLuint hostFBO;
};

static const uint32_t FF_SET_PARAMETER     = 8;
static const uint32_t FF_PROCESS_OPENGL    = 17;
static const uint32_t FF_INSTANTIATE_GL    = 18;
static const uint32_t FF_DEINSTANTIATE_GL  = 19;
static const uint32_t FF_DEINITIALISE      = 2;
static const uint32_t FF_INITIALISE_V2     = 34;

static bool CreateContext()
{
#if defined( __APPLE__ )
	CGLPixelFormatAttribute attrs[] = { kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_GL4_Core,
		                                kCGLPFAAllowOfflineRenderers, kCGLPFAColorSize, (CGLPixelFormatAttribute)24,
		                                (CGLPixelFormatAttribute)0 };
	CGLPixelFormatObj pf = nullptr;
	GLint n              = 0;
	if( CGLChoosePixelFormat( attrs, &pf, &n ) != kCGLNoError || !pf )
		return false;
	CGLContextObj ctx = nullptr;
	if( CGLCreateContext( pf, nullptr, &ctx ) != kCGLNoError )
		return false;
	CGLDestroyPixelFormat( pf );
	return CGLSetCurrentContext( ctx ) == kCGLNoError;
#else
	EGLDisplay d = eglGetDisplay( EGL_DEFAULT_DISPLAY );
	eglInitialize( d, nullptr, nullptr );
	eglBindAPI( EGL_OPENGL_API );
	EGLint ca[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE };
	EGLConfig c;
	EGLint n;
	eglChooseConfig( d, ca, &c, 1, &n );
	EGLint pa[]    = { EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE };
	EGLSurface s   = eglCreatePbufferSurface( d, c, pa );
	EGLint xa[]    = { EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 1, EGL_CONTEXT_OPENGL_PROFILE_MASK,
		               EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE };
	EGLContext ctx = eglCreateContext( d, c, EGL_NO_CONTEXT, xa );
	if( !ctx )
		return false;
	eglMakeCurrent( d, s, s, ctx );
	glewExperimental = GL_TRUE;
	glewInit();
	glGetError();
	return true;
#endif
}

static void SetFloat( PlugMain m, void* inst, uint32_t index, float v )
{
	SetParam p{ index, {} };
	std::memcpy( &p.value.UIntValue, &v, 4 );
	FFMixed in;
	in.PointerValue = &p;
	m( FF_SET_PARAMETER, in, inst );
}

int main( int argc, char** argv )
{
	if( argc < 5 )
	{
		std::fprintf( stderr, "usage: %s <plugin> <url> <seconds> <out.ppm> [expect-red-over-blue]\n", argv[ 0 ] );
		return 2;
	}
	const char* pluginPath = argv[ 1 ];
	const char* url        = argv[ 2 ];
	const int seconds      = std::atoi( argv[ 3 ] );
	const char* outPath    = argv[ 4 ];
	const bool expectRB    = argc > 5;

	// TEST_LOCALE=pt_PT.UTF-8: run with a decimal-comma locale like a host on a
	// Portuguese system (libmpv refuses to start unless LC_NUMERIC is "C").
	if( const char* loc = std::getenv( "TEST_LOCALE" ) )
	{
		const char* got = std::setlocale( LC_ALL, loc );
		std::printf( "locale: %s (LC_NUMERIC=%s)\n", got ? got : "FAILED", std::setlocale( LC_NUMERIC, nullptr ) );
	}

	if( !CreateContext() )
	{
		std::printf( "FAIL: could not create an OpenGL 4.1 core context\n" );
		return 1;
	}
	std::printf( "GL: %s / %s\n", glGetString( GL_VERSION ), glGetString( GL_RENDERER ) );

	void* lib = dlopen( pluginPath, RTLD_NOW | RTLD_LOCAL );
	if( !lib )
	{
		std::printf( "FAIL: dlopen: %s\n", dlerror() );
		return 1;
	}
	PlugMain m = (PlugMain)dlsym( lib, "plugMain" );
	if( !m )
	{
		std::printf( "FAIL: no plugMain\n" );
		return 1;
	}
	FFMixed zero{};
	m( FF_INITIALISE_V2, zero, nullptr );

	int W = 640, H = 360;// TEST_SIZE=WxH to change
	if( const char* size = std::getenv( "TEST_SIZE" ) )
		std::sscanf( size, "%dx%d", &W, &H );
	GLuint fbo, tex;
	glGenFramebuffers( 1, &fbo );
	glGenTextures( 1, &tex );
	glBindTexture( GL_TEXTURE_2D, tex );
	glTexImage2D( GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr );
	glBindTexture( GL_TEXTURE_2D, 0 );
	glBindFramebuffer( GL_FRAMEBUFFER, fbo );
	glFramebufferTexture2D( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0 );

	Viewport vp{ 0, 0, (GLuint)W, (GLuint)H };
	FFMixed in;
	in.PointerValue = &vp;
	void* inst      = m( FF_INSTANTIATE_GL, in, nullptr ).PointerValue;
	if( !inst || inst == (void*)(uintptr_t)0xFFFFFFFF )
	{
		std::printf( "FAIL: instantiate\n" );
		return 1;
	}

	SetFloat( m, inst, 9, 0.0f );// Quality 360p: quick to start
	// TEST_URL_DELAY_FRAMES=N: paste the URL only after N frames, from another
	// thread (like typing it in Resolume's UI while the clip is already playing).
	const char* delayEnv  = std::getenv( "TEST_URL_DELAY_FRAMES" );
	const int urlDelay    = delayEnv ? std::atoi( delayEnv ) : 0;
	SetParam p{ 0, {} };
	p.value.PointerValue = (void*)url;
	auto setUrl          = [ & ]() {
		FFMixed arg;
		arg.PointerValue = &p;
		m( FF_SET_PARAMETER, arg, inst );
	};
	std::thread uiThread;
	if( urlDelay == 0 )
		setUrl();

	std::vector< unsigned char > img( (size_t)W * H * 4 );
	ProcessGL pgl{ 0, nullptr, fbo };
	bool gotVideo   = false;
	bool matched    = false;
	int frames      = seconds * 30;
	double meanLum  = 0;
	frames += urlDelay;
	for( int i = 0; i < frames; ++i )
	{
		if( urlDelay > 0 && i == urlDelay )
			uiThread = std::thread( setUrl );
		glBindFramebuffer( GL_FRAMEBUFFER, fbo );
		glViewport( 0, 0, W, H );
		glClearColor( 0, 0, 0, 0 );
		glClear( GL_COLOR_BUFFER_BIT );
		in.PointerValue = &pgl;
		m( FF_PROCESS_OPENGL, in, inst );
		if( GLenum e = glGetError() )
			std::printf( "GL error 0x%x at frame %d\n", e, i );
		glFlush();
		std::this_thread::sleep_for( std::chrono::milliseconds( 33 ) );

		if( i % 15 != 14 && i != frames - 1 )
			continue;
		glBindFramebuffer( GL_FRAMEBUFFER, fbo );
		glReadPixels( 0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, img.data() );
		// Statistics over the middle of the frame (the status band sits at the bottom).
		double sum = 0;
		int opaque = 0, count = 0;
		for( int y = H / 3; y < H; y += 4 )
			for( int x = 0; x < W; x += 4 )
			{
				const unsigned char* px = &img[ ( (size_t)y * W + x ) * 4 ];
				sum += 0.2126 * px[ 0 ] + 0.7152 * px[ 1 ] + 0.0722 * px[ 2 ];
				opaque += px[ 3 ] > 200;
				++count;
			}
		meanLum = sum / count;
		gotVideo = opaque > count * 9 / 10 && meanLum > 8.0;
		if( expectRB )
		{
			const unsigned char* top = &img[ ( (size_t)( H - 20 ) * W + W / 2 ) * 4 ];
			const unsigned char* bot = &img[ ( (size_t)( H / 2 - 60 ) * W + W / 2 ) * 4 ];
			matched = top[ 0 ] > 200 && top[ 2 ] < 60 && bot[ 2 ] > 200 && bot[ 0 ] < 60;
			std::printf( "t=%.1fs top=%d,%d,%d bottom=%d,%d,%d\n", i / 30.0, top[ 0 ], top[ 1 ], top[ 2 ], bot[ 0 ],
			             bot[ 1 ], bot[ 2 ] );
		}
		else
		{
			std::printf( "t=%.1fs opaque=%d%% meanLuma=%.1f\n", i / 30.0, opaque * 100 / count, meanLum );
			if( gotVideo )
				break;
		}
	}

	FILE* f = std::fopen( outPath, "wb" );
	if( f )
	{
		std::fprintf( f, "P6 %d %d 255\n", W, H );
		for( int y = H - 1; y >= 0; --y )
			for( int x = 0; x < W; ++x )
			{
				const unsigned char* px = &img[ ( (size_t)y * W + x ) * 4 ];
				int bg                  = ( ( x / 16 + y / 16 ) % 2 ) ? 90 : 60;// checkerboard = transparent
				for( int k = 0; k < 3; ++k )
					std::fputc( std::min( 255, px[ k ] + ( 255 - px[ 3 ] ) * bg / 255 ), f );
			}
		std::fclose( f );
	}

	if( uiThread.joinable() )
		uiThread.join();
	in.PointerValue = nullptr;
	m( FF_DEINSTANTIATE_GL, in, inst );
	m( FF_DEINITIALISE, zero, nullptr );

	bool ok = expectRB ? matched : gotVideo;
	std::printf( "%s\n", ok ? "RESULT: OK, video frame rendered" : "RESULT: FAIL, no video frame" );
	return ok ? 0 : 1;
}
