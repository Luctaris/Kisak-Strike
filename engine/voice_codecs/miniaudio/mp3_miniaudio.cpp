//===========================================================================//
//
// Purpose: The engine's MP3 decoder. Implements IVAudio's stream decoder
//          on top of miniaudio (thirdparty/miniaudio-0.11.26).
//
//===========================================================================//

// miniaudio first: Source headers define macros (min/max etc.) that would collide with it.
#include "miniaudio.h"

#include <limits.h>

#include "interface.h"
#include "vaudio/ivaudio.h"
#include "tier0/dbg.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

class CMiniaudioMP3 : public IAudioStream
{
public:
	explicit CMiniaudioMP3( IAudioStreamEvent *pHandler )
		: m_pHandler( pHandler ), m_nReadOffset( 0 ), m_bInitialized( false )
	{
	}

	virtual ~CMiniaudioMP3()
	{
		if ( m_bInitialized )
			ma_decoder_uninit( &m_decoder );
	}

	bool Init()
	{
		// 16-bit output (what the engine's MP3 mixer expects); keep the file's native channel count and
		// sample rate. The engine resamples to the output rate itself (GetStreamOutputRate).
		ma_decoder_config config = ma_decoder_config_init( ma_format_s16, 0, 0 );
		config.encodingFormat = ma_encoding_format_mp3;

		if ( ma_decoder_init( OnRead, OnSeek, this, &config, &m_decoder ) != MA_SUCCESS )
			return false;
		m_bInitialized = true;

		// The engine's MP3 mixer only handles mono and stereo.
		if ( m_decoder.outputChannels < 1 || m_decoder.outputChannels > 2 )
		{
			Warning( "vaudio_miniaudio: unsupported MP3 channel count %u\n", m_decoder.outputChannels );
			return false;
		}
		return true;
	}

	// IAudioStream
	// Returns the number of BYTES of PCM written to pBuffer (0 at end of stream).
	virtual int Decode( void *pBuffer, unsigned int bufferSize )
	{
		const ma_uint32 frameSize = m_decoder.outputChannels * sizeof( ma_int16 );
		ma_uint64 framesRead = 0;
		ma_decoder_read_pcm_frames( &m_decoder, pBuffer, bufferSize / frameSize, &framesRead );
		return (int)( framesRead * frameSize );
	}

	virtual int GetOutputBits()			{ return 16; }
	virtual int GetOutputRate()			{ return (int)m_decoder.outputSampleRate; }
	virtual int GetOutputChannels()		{ return (int)m_decoder.outputChannels; }

	// Positions are in PCM frames. They are only used for save/restore, so they just need to
	// round-trip through this decoder.
	virtual unsigned int GetPosition()
	{
		ma_uint64 cursor = 0;
		ma_decoder_get_cursor_in_pcm_frames( &m_decoder, &cursor );
		return (unsigned int)cursor;
	}

	virtual void SetPosition( unsigned int position )
	{
		ma_decoder_seek_to_pcm_frame( &m_decoder, position );
	}

private:
	// Compressed data comes from the engine through IAudioStreamEvent::StreamRequestData,
	// addressed by byte offset (the engine skips any ID3 header itself).
	static ma_result OnRead( ma_decoder *pDecoder, void *pBufferOut, size_t bytesToRead, size_t *pBytesRead )
	{
		CMiniaudioMP3 *pThis = static_cast<CMiniaudioMP3 *>( pDecoder->pUserData );
		int nRequest = ( bytesToRead > (size_t)INT_MAX ) ? INT_MAX : (int)bytesToRead;
		int nRead = pThis->m_pHandler->StreamRequestData( pBufferOut, nRequest, pThis->m_nReadOffset );
		if ( nRead < 0 )
			nRead = 0;

		pThis->m_nReadOffset += nRead;
		*pBytesRead = (size_t)nRead;
		return ( nRead == 0 && bytesToRead > 0 ) ? MA_AT_END : MA_SUCCESS;
	}

	static ma_result OnSeek( ma_decoder *pDecoder, ma_int64 byteOffset, ma_seek_origin origin )
	{
		CMiniaudioMP3 *pThis = static_cast<CMiniaudioMP3 *>( pDecoder->pUserData );
		ma_int64 newOffset;
		switch ( origin )
		{
		case ma_seek_origin_start:		newOffset = byteOffset; break;
		case ma_seek_origin_current:	newOffset = pThis->m_nReadOffset + byteOffset; break;
		default:						return MA_NOT_IMPLEMENTED; // stream length isn't known up front
		}
		if ( newOffset < 0 || newOffset > INT_MAX )
			return MA_INVALID_ARGS;

		pThis->m_nReadOffset = (int)newOffset;
		return MA_SUCCESS;
	}

	IAudioStreamEvent	*m_pHandler;
	int					m_nReadOffset;
	bool				m_bInitialized;
	ma_decoder			m_decoder;
};


class CVAudioMiniaudio : public IVAudio
{
public:
	virtual IAudioStream *CreateMP3StreamDecoder( IAudioStreamEvent *pEventHandler )
	{
		CMiniaudioMP3 *pMP3 = new CMiniaudioMP3( pEventHandler );
		if ( !pMP3->Init() )
		{
			delete pMP3;
			return NULL;
		}
		return pMP3;
	}

	virtual void DestroyMP3StreamDecoder( IAudioStream *pDecoder )
	{
		delete pDecoder;
	}
};

static void *CreateVAudio_Miniaudio()
{
	return new CVAudioMiniaudio;
}

EXPOSE_INTERFACE_FN( CreateVAudio_Miniaudio, IVAudio, VAUDIO_INTERFACE_VERSION );
