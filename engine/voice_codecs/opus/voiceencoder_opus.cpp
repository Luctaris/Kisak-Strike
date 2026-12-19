//===========================================================================//
//
// Purpose: Voice codec "vaudio_opus". Uses Opus's CELT layer through the Opus custom-modes API,
//          so it can keep the sample rates, frame sizes and fixed packet sizes of Valve's old
//          CELT codec (vaudio_celt). The bitstream is not compatible with that codec.
//
//===========================================================================//

// Opus first, before Source headers.
#include "opus_custom.h"
#include "opus_defines.h"

#include "ivoicecodec.h"
#include "iframeencoder.h"
#include "tier0/dbg.h"

// NOTE: This has to be the last file included!
#include "tier0/memdbgon.h"

#define CHANNELS 1

struct OpusVoiceVersion_t
{
	int iSampleRate;
	int iRawFrameSize;	// samples per frame
	int iPacketSize;	// bytes per encoded frame (constant bitrate)
};

// Indexed by the quality passed to Init(), which is VOICE_CURRENT_VERSION in the engine.
static const OpusVoiceVersion_t g_OpusVersion[] =
{
	{ 44100, 256, 120 },
	{ 22050, 120,  60 },
	{ 22050, 256,  60 },
	{ 22050, 512,  64 },
};
static const int OPUS_VOICE_VERSION_COUNT = sizeof( g_OpusVersion ) / sizeof( g_OpusVersion[0] );

class VoiceEncoder_Opus : public IFrameEncoder
{
public:
	VoiceEncoder_Opus() : m_pEncoder( NULL ), m_pDecoder( NULL ), m_pMode( NULL ), m_iVersion( 0 ) {}
	virtual ~VoiceEncoder_Opus() { TermStates(); }

	// IFrameEncoder
	virtual bool Init( int quality, int &rawFrameSize, int &encodedFrameSize )
	{
		if ( quality < 0 || quality >= OPUS_VOICE_VERSION_COUNT )
			return false;

		m_iVersion = quality;
		const OpusVoiceVersion_t &ver = g_OpusVersion[m_iVersion];

		int err = OPUS_OK;
		m_pMode = opus_custom_mode_create( ver.iSampleRate, ver.iRawFrameSize, &err );
		if ( !m_pMode || err != OPUS_OK )
		{
			Warning( "vaudio_opus: opus_custom_mode_create(%d, %d) failed: %s\n", ver.iSampleRate, ver.iRawFrameSize, opus_strerror( err ) );
			return false;
		}

		m_pEncoder = opus_custom_encoder_create( m_pMode, CHANNELS, &err );
		if ( !m_pEncoder || err != OPUS_OK )
			return false;
		m_pDecoder = opus_custom_decoder_create( m_pMode, CHANNELS, &err );
		if ( !m_pDecoder || err != OPUS_OK )
			return false;

		// Constant bitrate: the frame codec framework expects every packet to be exactly iPacketSize bytes.
		opus_custom_encoder_ctl( m_pEncoder, OPUS_SET_VBR( 0 ) );
		opus_custom_encoder_ctl( m_pEncoder, OPUS_SET_COMPLEXITY( 10 ) );

		if ( !ResetState() )
			return false;

		rawFrameSize = ver.iRawFrameSize * BYTES_PER_SAMPLE;
		encodedFrameSize = ver.iPacketSize;
		return true;
	}

	virtual void Release()
	{
		delete this;
	}

	virtual void EncodeFrame( const char *pUncompressedBytes, char *pCompressed )
	{
		const OpusVoiceVersion_t &ver = g_OpusVersion[m_iVersion];
		unsigned char *pOut = (unsigned char *)pCompressed;

		int nBytes = opus_custom_encode( m_pEncoder, (const opus_int16 *)pUncompressedBytes, ver.iRawFrameSize, pOut, ver.iPacketSize );
		if ( nBytes < 0 )
		{
			nBytes = 0;
		}
		// CBR should fill the packet exactly; zero any remainder so we never send uninitialized bytes.
		for ( int i = nBytes; i < ver.iPacketSize; i++ )
		{
			pOut[i] = 0;
		}
	}

	virtual void DecodeFrame( const char *pCompressed, char *pDecompressedBytes )
	{
		const OpusVoiceVersion_t &ver = g_OpusVersion[m_iVersion];
		opus_int16 *pPCM = (opus_int16 *)pDecompressedBytes;

		// NULL means a lost packet: let Opus conceal it.
		int nSamples = pCompressed
			? opus_custom_decode( m_pDecoder, (const unsigned char *)pCompressed, ver.iPacketSize, pPCM, ver.iRawFrameSize )
			: opus_custom_decode( m_pDecoder, NULL, 0, pPCM, ver.iRawFrameSize );

		if ( nSamples < 0 )
		{
			// Corrupt packet: output silence rather than whatever was in the buffer.
			for ( int i = 0; i < ver.iRawFrameSize; i++ )
			{
				pPCM[i] = 0;
			}
		}
	}

	virtual bool ResetState()
	{
		if ( !m_pEncoder || !m_pDecoder )
			return false;

		opus_custom_encoder_ctl( m_pEncoder, OPUS_RESET_STATE );
		opus_custom_decoder_ctl( m_pDecoder, OPUS_RESET_STATE );
		return true;
	}

private:
	void TermStates()
	{
		if ( m_pEncoder )
		{
			opus_custom_encoder_destroy( m_pEncoder );
			m_pEncoder = NULL;
		}
		if ( m_pDecoder )
		{
			opus_custom_decoder_destroy( m_pDecoder );
			m_pDecoder = NULL;
		}
		if ( m_pMode )
		{
			opus_custom_mode_destroy( m_pMode );
			m_pMode = NULL;
		}
	}

	OpusCustomEncoder	*m_pEncoder;
	OpusCustomDecoder	*m_pDecoder;
	OpusCustomMode		*m_pMode;
	int					m_iVersion;
};

extern IVoiceCodec *CreateVoiceCodec_Frame( IFrameEncoder *pEncoder );

void *CreateOpusVoiceCodec()
{
	IFrameEncoder *pEncoder = new VoiceEncoder_Opus;
	return CreateVoiceCodec_Frame( pEncoder );
}

EXPOSE_INTERFACE_FN( CreateOpusVoiceCodec, IVoiceCodec, "vaudio_opus" )
