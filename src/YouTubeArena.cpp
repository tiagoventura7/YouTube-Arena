#include "YouTubeArena.h"
#include "Platform.h"
#include "StatusFont.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace ffglex;

enum ParamIndex : FFUInt32
{
	PT_URL,
	PT_RELOAD,
	PT_PLAY,
	PT_LOOP,
	PT_RESTART,
	PT_POSITION,
	PT_SPEED,
	PT_VOLUME,
	PT_MUTE,
	PT_QUALITY,
	PT_FIT,
	PT_FLIP,
	PT_HWDEC,
	PT_UPDATE_YTDLP,
	PT_COMPATIBLE,
	PT_COOKIES,
	PT_PASTE,
};

static CFFGLPluginInfo PluginInfo(
	PluginFactory< YouTubeArena >,           // Create method
	"YTAR",                                  // Plugin unique ID (4 chars)
	"YouTube Arena",                         // Plugin name
	2,                                       // API major version number
	1,                                       // API minor version number
	1,                                       // Plugin major version number
	0,                                       // Plugin minor version number
	FF_SOURCE,                               // Plugin type
	"Plays YouTube videos and live streams", // Plugin description
	"YouTube Arena by Tiago Ventura - libmpv + yt-dlp" // About
);

static const char vertexShaderCode[] = R"(#version 410 core
layout( location = 0 ) in vec4 vPosition;
layout( location = 1 ) in vec2 vUV;
out vec2 uv;
void main()
{
	gl_Position = vPosition;
	uv = vUV;
}
)";

static const char fragmentShaderCode[] = R"(#version 410 core
uniform sampler2D frame;
in vec2 uv;
out vec4 fragColor;
void main()
{
	fragColor = texture( frame, uv );
}
)";

static const int kHeights[] = { 360, 480, 720, 1080, 1440, 2160, 0 };

YouTubeArena::YouTubeArena()
{
	SetMinInputs( 0 );
	SetMaxInputs( 0 );

	SetParamInfo( PT_URL, "URL", FF_TYPE_TEXT, "" );
	SetParamInfo( PT_RELOAD, "Reload", FF_TYPE_EVENT, false );
	SetParamInfo( PT_PLAY, "Play", FF_TYPE_BOOLEAN, true );
	SetParamInfo( PT_LOOP, "Loop", FF_TYPE_BOOLEAN, true );
	SetParamInfo( PT_RESTART, "Restart", FF_TYPE_EVENT, false );
	SetParamInfo( PT_POSITION, "Seek", FF_TYPE_STANDARD, 0.0f );
	SetParamInfo( PT_SPEED, "Speed", FF_TYPE_STANDARD, 1.0f );
	SetParamRange( PT_SPEED, 0.1f, 4.0f );
	SetParamInfo( PT_VOLUME, "Volume", FF_TYPE_STANDARD, 1.0f );
	SetParamInfo( PT_MUTE, "Mute", FF_TYPE_BOOLEAN, false );

	SetOptionParamInfo( PT_QUALITY, "Quality", 7, 3.0f );
	SetParamElementInfo( PT_QUALITY, 0, "360p", 0.0f );
	SetParamElementInfo( PT_QUALITY, 1, "480p", 1.0f );
	SetParamElementInfo( PT_QUALITY, 2, "720p", 2.0f );
	SetParamElementInfo( PT_QUALITY, 3, "1080p", 3.0f );
	SetParamElementInfo( PT_QUALITY, 4, "1440p", 4.0f );
	SetParamElementInfo( PT_QUALITY, 5, "4K", 5.0f );
	SetParamElementInfo( PT_QUALITY, 6, "Best", 6.0f );

	SetOptionParamInfo( PT_FIT, "Fit", 3, 0.0f );
	SetParamElementInfo( PT_FIT, 0, "Fit", 0.0f );
	SetParamElementInfo( PT_FIT, 1, "Fill", 1.0f );
	SetParamElementInfo( PT_FIT, 2, "Stretch", 2.0f );

	SetParamInfo( PT_FLIP, "Flip Vertical", FF_TYPE_BOOLEAN, false );

	SetOptionParamInfo( PT_HWDEC, "HW Decode", 3, 1.0f );
	SetParamElementInfo( PT_HWDEC, 0, "Off", 0.0f );
	SetParamElementInfo( PT_HWDEC, 1, "Auto (copy)", 1.0f );
	SetParamElementInfo( PT_HWDEC, 2, "Auto (zero-copy)", 2.0f );

	SetParamInfo( PT_UPDATE_YTDLP, "Update yt-dlp", FF_TYPE_EVENT, false );
	SetParamInfo( PT_COMPATIBLE, "Compatible Render", FF_TYPE_BOOLEAN, false );

	SetOptionParamInfo( PT_COOKIES, "Cookies", 6, 0.0f );
	SetParamElementInfo( PT_COOKIES, 0, "None", 0.0f );
	SetParamElementInfo( PT_COOKIES, 1, "Chrome", 1.0f );
	SetParamElementInfo( PT_COOKIES, 2, "Firefox", 2.0f );
	SetParamElementInfo( PT_COOKIES, 3, "Safari", 3.0f );
	SetParamElementInfo( PT_COOKIES, 4, "Edge", 4.0f );
	SetParamElementInfo( PT_COOKIES, 5, "Brave", 5.0f );

	SetParamInfo( PT_PASTE, "Paste URL", FF_TYPE_EVENT, false );

	static bool loggedOnce = false;
	if( !loggedOnce )
	{
		loggedOnce = true;
		yta::LogF( "YouTube Arena %s loaded from %s", YTA_VERSION, yta::PluginPath().c_str() );
	}
}

YouTubeArena::~YouTubeArena()
{
}

// ---------------------------------------------------------------------------
// Status text
// ---------------------------------------------------------------------------
static std::vector< unsigned > DecodeUtf8( const std::string& s )
{
	std::vector< unsigned > out;
	for( size_t i = 0; i < s.size(); )
	{
		unsigned char c = (unsigned char)s[ i ];
		unsigned cp     = '?';
		size_t n        = 1;
		if( c < 0x80 )
			cp = c;
		else if( ( c >> 5 ) == 6 && i + 1 < s.size() )
			cp = ( ( c & 0x1f ) << 6 ) | ( s[ i + 1 ] & 0x3f ), n = 2;
		else if( ( c >> 4 ) == 14 && i + 2 < s.size() )
			cp = ( ( c & 0x0f ) << 12 ) | ( ( s[ i + 1 ] & 0x3f ) << 6 ) | ( s[ i + 2 ] & 0x3f ), n = 3;
		else if( ( c >> 3 ) == 30 )
			n = 4;
		if( cp == 0x2026 )// ellipsis
		{
			out.insert( out.end(), { '.', '.', '.' } );
		}
		else
			out.push_back( ( cp >= (unsigned)yta::kFontFirst && cp <= (unsigned)yta::kFontLast ) ? cp : '?' );
		i += n;
	}
	return out;
}

/// Word-wraps `text` to lines of at most `maxChars` characters.
static void Wrap( const std::vector< unsigned >& text, size_t maxChars, std::vector< std::vector< unsigned > >& lines )
{
	std::vector< unsigned > line, word;
	auto flushWord = [ & ]() {
		while( !word.empty() )
		{
			size_t room = line.empty() ? maxChars : ( line.size() + 1 < maxChars ? maxChars - line.size() - 1 : 0 );
			if( word.size() <= room )
			{
				if( !line.empty() )
					line.push_back( ' ' );
				line.insert( line.end(), word.begin(), word.end() );
				word.clear();
			}
			else if( line.empty() )
			{
				// a single word longer than a line (URLs, paths): hard break
				line.assign( word.begin(), word.begin() + maxChars );
				word.erase( word.begin(), word.begin() + maxChars );
				lines.push_back( line );
				line.clear();
			}
			else
			{
				lines.push_back( line );
				line.clear();
			}
		}
	};
	for( unsigned cp : text )
	{
		if( cp == ' ' )
			flushWord();
		else
			word.push_back( cp );
	}
	flushWord();
	if( !line.empty() )
		lines.push_back( line );
}

void YouTubeArena::DrawStatus( GLsizei w, GLsizei h )
{
	bool isError     = false;
	uint64_t version = 0;
	std::string text = player.GetStatus( isError, version );
	if( text.empty() )
		return;

	if( version != statusDrawnVersion || w != statusDrawnW || h != statusDrawnH || !statusTexture )
	{
		statusDrawnVersion = version;
		statusDrawnW       = w;
		statusDrawnH       = h;

		const int scale   = std::max( 1, (int)h / 420 );
		const int glyphW  = yta::kFontW * scale;
		const int glyphH  = yta::kFontH * scale;
		const int pad     = 8 * scale;
		size_t maxChars   = (size_t)std::max( 8, ( (int)w - 2 * pad ) / glyphW );

		std::vector< std::vector< unsigned > > lines;
		Wrap( DecodeUtf8( "YouTube Arena: " + text ), maxChars, lines );
		size_t messageLines = lines.size();
		if( isError )
			Wrap( DecodeUtf8( "Log: " + yta::LogFilePathForDisplay() ), maxChars, lines );

		const int bw = (int)w;
		const int bh = (int)lines.size() * glyphH + 2 * pad;
		std::vector< unsigned char > pixels( (size_t)bw * bh * 4 );
		// translucent black band (premultiplied alpha)
		for( size_t i = 0; i < pixels.size(); i += 4 )
			pixels[ i + 3 ] = 170;

		for( size_t li = 0; li < lines.size(); ++li )
		{
			const auto& line = lines[ li ];
			bool dim         = li >= messageLines;
			unsigned char r = 255, g = 255, b = 255;
			if( isError && !dim )
				r = 255, g = 196, b = 64;
			else if( dim )
				r = g = b = 190;
			int x0 = ( bw - (int)line.size() * glyphW ) / 2;
			int y0 = pad + (int)li * glyphH;// from the top
			for( size_t ci = 0; ci < line.size(); ++ci )
			{
				const unsigned char* glyph = yta::kFont[ line[ ci ] - yta::kFontFirst ];
				for( int gy = 0; gy < yta::kFontH; ++gy )
					for( int gx = 0; gx < yta::kFontW; ++gx )
					{
						if( !( glyph[ gy ] & ( 0x80 >> gx ) ) )
							continue;
						for( int sy = 0; sy < scale; ++sy )
							for( int sx = 0; sx < scale; ++sx )
							{
								int px = x0 + (int)ci * glyphW + gx * scale + sx;
								int py = y0 + gy * scale + sy;
								if( px < 0 || px >= bw || py < 0 || py >= bh )
									continue;
								size_t idx = ( (size_t)( bh - 1 - py ) * bw + px ) * 4;// GL rows go bottom-up
								pixels[ idx + 0 ] = r;
								pixels[ idx + 1 ] = g;
								pixels[ idx + 2 ] = b;
								pixels[ idx + 3 ] = 255;
							}
					}
			}
		}

		if( !statusTexture )
			glGenTextures( 1, &statusTexture );
		glBindTexture( GL_TEXTURE_2D, statusTexture );
		glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST );
		glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST );
		glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
		glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
		glPixelStorei( GL_UNPACK_ALIGNMENT, 1 );
		glTexImage2D( GL_TEXTURE_2D, 0, GL_RGBA8, bw, bh, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data() );
		glPixelStorei( GL_UNPACK_ALIGNMENT, 4 );
		glBindTexture( GL_TEXTURE_2D, 0 );
		statusTexW = bw;
		statusTexH = bh;
	}

	// Draw the band at the bottom of the frame, blended over the video.
	glViewport( currentViewport.x, currentViewport.y, statusTexW, std::min( statusTexH, h ) );
	glEnable( GL_BLEND );
	glBlendFunc( GL_ONE, GL_ONE_MINUS_SRC_ALPHA );
	{
		ScopedShaderBinding shaderBinding( shader.GetGLID() );
		ScopedSamplerActivation activateSampler( 0 );
		Scoped2DTextureBinding textureBinding( statusTexture );
		glUniform1i( textureLocation, 0 );
		quad.Draw();
	}
	glDisable( GL_BLEND );
	glBlendFunc( GL_ONE, GL_ZERO );
	glViewport( currentViewport.x, currentViewport.y, currentViewport.width, currentViewport.height );
}

int YouTubeArena::MaxHeight() const
{
	int i = (int)std::lround( quality );
	if( i < 0 || i > 6 )
		i = 3;
	return kHeights[ i ];
}

FFResult YouTubeArena::InitGL( const FFGLViewportStruct* vp )
{
	yta::LogF( "InitGL %ux%u, OpenGL %s (%s)", vp->width, vp->height, (const char*)glGetString( GL_VERSION ),
	           (const char*)glGetString( GL_RENDERER ) );
	if( !shader.Compile( vertexShaderCode, fragmentShaderCode ) || !quad.Initialise() )
	{
		yta::Log( "InitGL: shader/quad initialisation failed" );
		DeInitGL();
		return FF_FAIL;
	}
	{
		ScopedShaderBinding binding( shader.GetGLID() );
		textureLocation = shader.FindUniform( "frame" );
	}

	yta::LogF( "[%p] InitGL", (void*)this );
	openedUrl.clear();
	openedHeight = -1;
	std::string error;
	if( !player.Startup( error ) )
	{
		std::string msg = "YouTube Arena: " + error + " (log: " + yta::LogFilePath() + ")";
		yta::Log( msg );
		FFGLLog::LogToHost( msg.c_str() );
	}
	else
	{
		FFGLLog::LogToHost( ( "YouTube Arena: log file " + yta::LogFilePath() ).c_str() );
	}
	hasFrame = false;
	return CFFGLPlugin::InitGL( vp );
}

FFResult YouTubeArena::DeInitGL()
{
	player.Shutdown();
	fbo.Release();
	if( statusTexture )
		glDeleteTextures( 1, &statusTexture );
	statusTexture      = 0;
	statusDrawnVersion = ~0ull;
	shader.FreeGLResources();
	quad.Release();
	textureLocation = -1;
	hasFrame        = false;
	return FF_SUCCESS;
}

void YouTubeArena::ResetGLState( GLuint hostFBO )
{
	// mpv leaves its own GL state behind; FFGL requires the default state.
	glBindFramebuffer( GL_FRAMEBUFFER, hostFBO );
	glViewport( currentViewport.x, currentViewport.y, currentViewport.width, currentViewport.height );
	glUseProgram( 0 );
	glBindVertexArray( 0 );
	glBindBuffer( GL_ARRAY_BUFFER, 0 );
	glBindBuffer( GL_PIXEL_UNPACK_BUFFER, 0 );
	glBindBuffer( GL_PIXEL_PACK_BUFFER, 0 );
	glBindBuffer( GL_UNIFORM_BUFFER, 0 );
	for( GLuint i = 0; i < 16; ++i )
	{
		glActiveTexture( GL_TEXTURE0 + i );
		glBindTexture( GL_TEXTURE_2D, 0 );
		glBindTexture( GL_TEXTURE_RECTANGLE, 0 );
		glBindTexture( GL_TEXTURE_3D, 0 );
		glBindSampler( i, 0 );
	}
	glActiveTexture( GL_TEXTURE0 );
	glDisable( GL_BLEND );
	glBlendFunc( GL_ONE, GL_ZERO );
	glBlendEquation( GL_FUNC_ADD );
	glDisable( GL_SCISSOR_TEST );
	glDisable( GL_DEPTH_TEST );
	glDisable( GL_CULL_FACE );
	glDisable( GL_FRAMEBUFFER_SRGB );
	glColorMask( GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE );
	glPixelStorei( GL_UNPACK_ALIGNMENT, 4 );
	glPixelStorei( GL_UNPACK_ROW_LENGTH, 0 );
	glPixelStorei( GL_PACK_ALIGNMENT, 4 );
	glPixelStorei( GL_PACK_ROW_LENGTH, 0 );
}

FFResult YouTubeArena::ProcessOpenGL( ProcessOpenGLStruct* pGL )
{
	GLuint hostFBO = pGL ? pGL->HostFBO : 0;
	GLsizei w      = (GLsizei)currentViewport.width;
	GLsizei h      = (GLsizei)currentViewport.height;
	if( w <= 0 || h <= 0 )
		return FF_SUCCESS;

	bool force = false;
	if( fbo.GetGLID() == 0 || (GLsizei)fbo.GetWidth() != w || (GLsizei)fbo.GetHeight() != h )
	{
		fbo.Release();
		if( !fbo.Initialise( w, h, GL_RGBA8 ) )
			return FF_FAIL;
		glBindFramebuffer( GL_FRAMEBUFFER, fbo.GetGLID() );
		glClearColor( 0.0f, 0.0f, 0.0f, 0.0f );
		glClear( GL_COLOR_BUFFER_BIT );
		glBindFramebuffer( GL_FRAMEBUFFER, hostFBO );
		force = hasFrame;// redraw the current frame at the new size
	}

	force = force || ( forceRedraw && hasFrame );
	forceRedraw = false;

	SyncUrl();

	if( player.IsRunning() )
	{
		// FLIP_Y=1 makes mpv render with OpenGL's bottom-left origin, which is
		// what Resolume expects from a texture.
		if( player.Render( fbo.GetGLID(), w, h, !flip, force ) )
			hasFrame = true;
		ResetGLState( hostFBO );
	}

	if( !hasFrame )
	{
		DrawStatus( w, h );// nothing to show yet: only the status message
		return FF_SUCCESS;
	}

	// Copy our frame into the host framebuffer. A blit is the cheapest path;
	// multisampled host framebuffers cannot be blit targets, so those get a
	// textured quad instead.
	GLint hostSamples = 0;
	glGetIntegerv( GL_SAMPLE_BUFFERS, &hostSamples );
	if( hostSamples == 0 )
	{
		glBindFramebuffer( GL_READ_FRAMEBUFFER, fbo.GetGLID() );
		glBindFramebuffer( GL_DRAW_FRAMEBUFFER, hostFBO );
		glBlitFramebuffer( 0, 0, w, h,
		                   currentViewport.x, currentViewport.y, currentViewport.x + w, currentViewport.y + h,
		                   GL_COLOR_BUFFER_BIT, GL_NEAREST );
		glBindFramebuffer( GL_FRAMEBUFFER, hostFBO );
		DrawStatus( w, h );
		return FF_SUCCESS;
	}

	{
	ScopedShaderBinding shaderBinding( shader.GetGLID() );
	ScopedSamplerActivation activateSampler( 0 );
	Scoped2DTextureBinding textureBinding( fbo.GetTextureInfo().Handle );
	glUniform1i( textureLocation, 0 );
	quad.Draw();
	}
	DrawStatus( w, h );
	return FF_SUCCESS;
}

/// Opens the URL / quality the host last set, if the player is not already on it.
/// Done here, on the render thread, so a URL that arrives from another thread or
/// while mpv is still starting can never be lost.
void YouTubeArena::SyncUrl()
{
	if( !player.IsRunning() )
		return;
	std::string current;
	{
		std::lock_guard< std::mutex > lock( urlMutex );
		current = url;
	}
	int height = MaxHeight();
	if( current == openedUrl && height == openedHeight )
		return;
	bool urlChanged = current != openedUrl;
	openedUrl       = current;
	openedHeight    = height;
	if( !urlChanged && current.empty() )
		return;// quality changed with nothing loaded
	yta::LogF( "[%p] opening \"%s\" (max height %d)", (void*)this, current.c_str(), height );
	player.Open( current, height );
}

static bool Rising( float& last, float value )
{
	bool fire = value > 0.5f && last <= 0.5f;
	last      = value;
	return fire;
}

FFResult YouTubeArena::SetFloatParameter( unsigned int index, float value )
{
	switch( index )
	{
	case PT_RELOAD:
		if( Rising( lastReload, value ) )
			player.Reload();
		break;
	case PT_PLAY:
		play = value > 0.5f;
		player.SetPaused( !play );
		break;
	case PT_LOOP:
		loop = value > 0.5f;
		player.SetLoop( loop );
		break;
	case PT_RESTART:
		if( Rising( lastRestart, value ) )
			player.Restart();
		break;
	case PT_POSITION:
		if( std::fabs( value - position ) > 0.0001f )
		{
			position = value;
			player.SeekPercent( value * 100.0 );
		}
		break;
	case PT_SPEED:
		if( value != speed )
		{
			speed = value;
			player.SetSpeed( value );
		}
		break;
	case PT_VOLUME:
		if( value != volume )
		{
			volume = value;
			player.SetVolume( value );
		}
		break;
	case PT_MUTE:
		mute = value > 0.5f;
		player.SetMute( mute );
		break;
	case PT_QUALITY:
		quality = value;// re-resolved from ProcessOpenGL (see SyncUrl)
		break;
	case PT_FIT:
		fit = value;
		player.SetFit( (yta::FitMode)(int)std::lround( value ) );
		break;
	case PT_FLIP:
		if( ( value > 0.5f ) != flip )
		{
			flip        = value > 0.5f;
			forceRedraw = true;// re-render even when paused
		}
		break;
	case PT_HWDEC:
		hwdecode = value;
		player.SetHwDecode( (yta::HwDecode)(int)std::lround( value ) );
		break;
	case PT_UPDATE_YTDLP:
		if( Rising( lastUpdate, value ) )
			player.UpdateYtDlp();
		break;
	case PT_PASTE:
		if( Rising( lastPaste, value ) )
		{
			std::string clip = yta::ReadClipboardText();
			size_t a         = clip.find_first_not_of( " \t\r\n" );
			size_t b         = clip.find_last_not_of( " \t\r\n" );
			clip             = a == std::string::npos ? std::string() : clip.substr( a, b - a + 1 );
			yta::LogF( "[%p] Paste URL from clipboard: \"%s\"", (void*)this, clip.c_str() );
			if( !clip.empty() && clip.find( '\n' ) == std::string::npos && clip.size() < 4096 )
			{
				std::lock_guard< std::mutex > lock( urlMutex );
				url = clip;
			}
		}
		break;
	case PT_COOKIES:
	{
		static const char* browsers[] = { "", "chrome", "firefox", "safari", "edge", "brave" };
		int i                         = (int)std::lround( value );
		if( i < 0 || i > 5 )
			i = 0;
		cookies = (float)i;
		player.SetCookiesBrowser( browsers[ i ] );
		break;
	}
	case PT_COMPATIBLE:
		if( ( value > 0.5f ) != compatible )
		{
			compatible  = value > 0.5f;
			forceRedraw = true;
			player.SetCompatibleRender( compatible );
		}
		break;
	default:
		return FF_FAIL;
	}
	return FF_SUCCESS;
}

float YouTubeArena::GetFloatParameter( unsigned int index )
{
	switch( index )
	{
	case PT_RELOAD:
		return lastReload;
	case PT_PLAY:
		return play ? 1.0f : 0.0f;
	case PT_LOOP:
		return loop ? 1.0f : 0.0f;
	case PT_RESTART:
		return lastRestart;
	case PT_POSITION:
		return position;
	case PT_SPEED:
		return speed;
	case PT_VOLUME:
		return volume;
	case PT_MUTE:
		return mute ? 1.0f : 0.0f;
	case PT_QUALITY:
		return quality;
	case PT_FIT:
		return fit;
	case PT_FLIP:
		return flip ? 1.0f : 0.0f;
	case PT_HWDEC:
		return hwdecode;
	case PT_UPDATE_YTDLP:
		return lastUpdate;
	case PT_COMPATIBLE:
		return compatible ? 1.0f : 0.0f;
	case PT_COOKIES:
		return cookies;
	case PT_PASTE:
		return lastPaste;
	}
	return 0.0f;
}

FFResult YouTubeArena::SetTextParameter( unsigned int index, const char* value )
{
	if( index != PT_URL )
		return FF_FAIL;
	std::string newUrl = value ? value : "";
	std::lock_guard< std::mutex > lock( urlMutex );
	yta::LogF( "[%p] URL parameter set: \"%s\"", (void*)this, newUrl.c_str() );
	url = newUrl;// opened from ProcessOpenGL (see SyncUrl)
	return FF_SUCCESS;
}

char* YouTubeArena::GetTextParameter( unsigned int index )
{
	if( index == PT_URL )
	{
		std::lock_guard< std::mutex > lock( urlMutex );
		urlReturned = url;
		return const_cast< char* >( urlReturned.c_str() );
	}
	return CFFGLPlugin::GetTextParameter( index );
}

char* YouTubeArena::GetParameterDisplay( unsigned int index )
{
	char buffer[ 64 ];
	switch( index )
	{
	case PT_SPEED:
		std::snprintf( buffer, sizeof( buffer ), "%.2fx", speed );
		break;
	case PT_VOLUME:
		std::snprintf( buffer, sizeof( buffer ), "%d%%", (int)std::lround( volume * 100.0f ) );
		break;
	case PT_POSITION:
		std::snprintf( buffer, sizeof( buffer ), "%.1f%%", position * 100.0f );
		break;
	default:
		return CFFGLPlugin::GetParameterDisplay( index );
	}
	displayBuffer = buffer;
	return const_cast< char* >( displayBuffer.c_str() );
}
