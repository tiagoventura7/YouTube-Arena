#pragma once
#include <FFGLSDK.h>
#include <mutex>
#include <string>

#include "Player.h"

/// Resolume source plugin that plays YouTube (and anything else yt-dlp or
/// mpv understand) through libmpv's OpenGL renderer.
class YouTubeArena : public CFFGLPlugin
{
public:
	YouTubeArena();
	~YouTubeArena() override;

	FFResult InitGL( const FFGLViewportStruct* vp ) override;
	FFResult ProcessOpenGL( ProcessOpenGLStruct* pGL ) override;
	FFResult DeInitGL() override;

	FFResult SetFloatParameter( unsigned int index, float value ) override;
	float GetFloatParameter( unsigned int index ) override;
	FFResult SetTextParameter( unsigned int index, const char* value ) override;
	char* GetTextParameter( unsigned int index ) override;
	char* GetParameterDisplay( unsigned int index ) override;

private:
	int MaxHeight() const;
	void ResetGLState( GLuint hostFBO );
	void DrawStatus( GLsizei w, GLsizei h );
	void SyncUrl();

	yta::Player player;

	ffglex::FFGLShader shader;
	ffglex::FFGLScreenQuad quad;
	ffglex::FFGLFBO fbo;
	GLint textureLocation = -1;

	// on-screen status message
	GLuint statusTexture        = 0;
	GLsizei statusTexW          = 0;
	GLsizei statusTexH          = 0;
	uint64_t statusDrawnVersion = ~0ull;
	GLsizei statusDrawnW        = 0;
	GLsizei statusDrawnH        = 0;
	bool statusVisible          = false;
	bool hasFrame         = false;
	bool forceRedraw      = false;

	// parameter values
	std::mutex urlMutex;
	std::string url;         // last value set by the host
	std::string urlReturned; // stable copy for GetTextParameter
	std::string openedUrl;   // what the player was last asked to open
	int openedHeight = -1;
	bool play          = true;
	bool loop          = true;
	bool mute          = false;
	bool flip          = false;
	bool compatible    = false;
	float position     = 0.0f;
	float speed        = 1.0f;
	float volume       = 1.0f;
	float quality      = 3.0f;// 1080p
	float fit          = 0.0f;
	float hwdecode     = 1.0f;// auto-copy
	float cookies      = 0.0f;// none
	float lastReload   = 0.0f;
	float lastRestart  = 0.0f;
	float lastUpdate   = 0.0f;
	float lastPaste    = 0.0f;
	std::string displayBuffer;
};
