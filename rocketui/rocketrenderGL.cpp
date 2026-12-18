#include "rocketrender.h"

#if defined RMLUI_PLATFORM_WIN32
#include <win32/IncludeWindows.h>
#include <gl/Gl.h>
#include <gl/Glu.h>
#elif defined RMLUI_PLATFORM_MACOSX
#include <AGL/agl.h>
#include <OpenGL/gl.h>
#include <OpenGL/glu.h>
#include <OpenGL/glext.h>
#elif defined RMLUI_PLATFORM_UNIX
#include <GL/glx.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/glu.h>
// The None define from X.h conflicts with RmlUi code base,
// use the constant 0L instead where necessary
#ifdef None
#undef None
#endif
#endif

#include <RmlUi/Core.h>

#include <string>
#include <utility>

RocketRender RocketRender::m_Instance;

RocketRender::RocketRender()
    : m_glContext( nullptr ), m_width( 0 ), m_height( 0 ), m_transformEnabled( false ),
      m_mode( MODE_DEFER ),
      m_pRecording( &m_frames[0] ), m_pPublished( &m_frames[1] ), m_pRendering( &m_frames[2] ),
      m_bPublishedNew( false ), m_frameSerial( 0 ), m_nextTexture( 1 ),
      m_statRecorded( 0 ), m_statOverwritten( 0 ), m_statImmediate( 0 ), m_statTexCreated( 0 ), m_statTexReleased( 0 ),
      m_statRecGeomLast( 0 ), m_statDocsLast( 0 ), m_curGeometry( 0 ), m_statLast(),
      m_statReplays( 0 ), m_statReplaysNew( 0 ), m_statReplaysWrongCtx( 0 ), m_statReplaysZero( 0 ),
      m_statGeomDrawn( 0 ), m_statGeomSkippedTex( 0 ), m_statGLTexCreated( 0 ), m_statGLTexReleased( 0 ),
      m_statLiveTextures( 0 ), m_statPendingOps( 0 ), m_statReplaySerial( 0 )
{
    ResetIntervalStats();
}

unsigned RocketRender::CountVisibleDocuments( Rml::Context *ctx )
{
    unsigned n = 0;
    for( int i = 0; i < ctx->GetNumDocuments(); i++ )
    {
        Rml::ElementDocument *doc = ctx->GetDocument( i );
        if( doc && doc->IsVisible() )
            n++;
    }
    return n;
}

void RocketRender::ResetIntervalStats()
{
    m_statRecGeomMin = UINT_MAX; m_statRecGeomMax = 0;
    m_statDocsMin = UINT_MAX; m_statDocsMax = 0;
    m_statImmGeomMin = UINT_MAX; m_statImmGeomMax = 0;
    m_statReplayDrawnMin.store( UINT_MAX, std::memory_order_relaxed );
    m_statReplayDrawnMax.store( 0, std::memory_order_relaxed );
    m_statLagMax.store( 0, std::memory_order_relaxed );
}

static void StatMinMax( unsigned v, unsigned &mn, unsigned &mx )
{
    if( v < mn ) mn = v;
    if( v > mx ) mx = v;
}

//-----------------------------------------------------------------------------
// Frame recording / replay (see rocketrender.h)
//-----------------------------------------------------------------------------
void RocketRender::RecordFrame( Rml::Context *ctx )
{
    m_pRecording->Clear();
    m_pRecording->ctx = ctx;
    m_pRecording->serial = ++m_frameSerial;

    m_curGeometry = 0;
    m_mode = MODE_RECORD;
    ctx->Render();
    m_mode = MODE_DEFER;

    m_statRecorded++;
    m_statRecGeomLast = m_curGeometry;
    StatMinMax( m_curGeometry, m_statRecGeomMin, m_statRecGeomMax );
    m_statDocsLast = CountVisibleDocuments( ctx );
    StatMinMax( m_statDocsLast, m_statDocsMin, m_statDocsMax );

    std::lock_guard<std::mutex> lock( m_mutex );
    if( m_bPublishedNew )
        m_statOverwritten++;    // the render thread never saw the previous frame
    std::swap( m_pRecording, m_pPublished );
    m_bPublishedNew = true;
}

void RocketRender::Replay( Rml::Context *ctx )
{
    bool bNew = false;
    unsigned latestSerial;
    {
        std::lock_guard<std::mutex> lock( m_mutex );
        if( m_bPublishedNew )
        {
            std::swap( m_pPublished, m_pRendering );
            m_bPublishedNew = false;
            bNew = true;
        }
        latestSerial = m_frameSerial;   // read under the lock that RecordFrame publishes with
    }

    RunTextureOps( m_pRendering->serial, false );

    const Frame_t &frame = *m_pRendering;
    m_statReplays.fetch_add( 1, std::memory_order_relaxed );
    if( bNew )
        m_statReplaysNew.fetch_add( 1, std::memory_order_relaxed );
    m_statReplaySerial.store( frame.serial, std::memory_order_relaxed );
    const unsigned lag = latestSerial > frame.serial ? latestSerial - frame.serial : 0;
    if( lag > m_statLagMax.load( std::memory_order_relaxed ) )
        m_statLagMax.store( lag, std::memory_order_relaxed );

    if( frame.ctx != ctx )
    {
        m_statReplaysWrongCtx.fetch_add( 1, std::memory_order_relaxed );
        return;
    }

    unsigned drawn = 0;

    for( const DrawCmd_t &cmd : frame.cmds )
    {
        switch( cmd.type )
        {
            case DrawCmd_t::GEOMETRY:
                if( GL_RenderGeometry( &frame.vertices[cmd.firstVertex], &frame.indices[cmd.firstIndex], cmd.numIndices, cmd.texture, cmd.tx, cmd.ty ) )
                    drawn++;
                break;
            case DrawCmd_t::SCISSOR_ENABLE:
                GL_EnableScissorRegion( cmd.x != 0 );
                break;
            case DrawCmd_t::SCISSOR_RECT:
                GL_SetScissorRegion( cmd.x, cmd.y, cmd.w, cmd.h );
                break;
            case DrawCmd_t::TRANSFORM:
                GL_SetTransform( cmd.x ? &frame.matrices[cmd.matrix] : nullptr );
                break;
        }
    }

    m_statGeomDrawn.fetch_add( drawn, std::memory_order_relaxed );
    if( drawn == 0 )
        m_statReplaysZero.fetch_add( 1, std::memory_order_relaxed );
    if( drawn < m_statReplayDrawnMin.load( std::memory_order_relaxed ) )
        m_statReplayDrawnMin.store( drawn, std::memory_order_relaxed );
    if( drawn > m_statReplayDrawnMax.load( std::memory_order_relaxed ) )
        m_statReplayDrawnMax.store( drawn, std::memory_order_relaxed );
}

void RocketRender::RenderImmediate( Rml::Context *ctx )
{
    // Everything recorded so far is obsolete for this (GL-owning) thread: apply all texture ops.
    RunTextureOps( 0, true );

    m_curGeometry = 0;
    m_mode = MODE_IMMEDIATE;
    ctx->Render();
    m_mode = MODE_DEFER;

    m_statImmediate++;
    StatMinMax( m_curGeometry, m_statImmGeomMin, m_statImmGeomMax );
}

void RocketRender::QueueTextureOp( TextureOp_t &&op )
{
    std::lock_guard<std::mutex> lock( m_mutex );
    m_textureOps.push_back( std::move( op ) );
}

// GL thread. Creates are always run; a release is run once the frame being replayed is newer
// than any frame that could still draw with the texture (or always, with bAll).
void RocketRender::RunTextureOps( unsigned replaySerial, bool bAll )
{
    {
        std::lock_guard<std::mutex> lock( m_mutex );
        if( m_textureOps.empty() )
            return;
        m_textureOpsWork.swap( m_textureOps );
    }

    std::vector<TextureOp_t> keep;
    for( TextureOp_t &op : m_textureOpsWork )
    {
        if( op.create )
            GL_CreateTexture( op.handle, op.pixels.data(), op.width, op.height );
        else if( bAll || op.serial < replaySerial )
            GL_ReleaseTexture( op.handle );
        else
            keep.push_back( std::move( op ) );
    }
    m_textureOpsWork.clear();

    if( !keep.empty() )
    {
        std::lock_guard<std::mutex> lock( m_mutex );
        // Releases kept back go first: anything queued meanwhile came after them.
        for( TextureOp_t &op : m_textureOps )
            keep.push_back( std::move( op ) );
        m_textureOps.swap( keep );
    }
}

void RocketRender::PrepareGLState()
{
    // We draw with the fixed-function pipeline: unbind togl's GLSL program. togl leaves the last one bound
    // (e.g. the VGUI text shader when ent_text overlays are on screen), and drawing through it makes the HUD
    // vanish. RestoreGLState() -> ForceFlushStates() nulls togl's program record, so it rebinds on its next draw.
    glUseProgram(0);
    glActiveTexture(GL_TEXTURE0);
    glDisable(GL_CULL_FACE);

    //make sure to set both of these to zero otherwise mesa will segfault even though it only mentions GL_ARRAY_BUFFER in the docs
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);



    //int backup0, backup1, backup2, backup3, backup4, backup5, backup6, backup7, backup8, backup9, backup10,
    //        backup11, backup12, backup13, backup14, backup15;
    //glGetVertexAttribIiv(0, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &backup0 );
    //glGetVertexAttribIiv(1, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &backup1 );
    //glGetVertexAttribIiv(2, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &backup2 );
    //glGetVertexAttribIiv(3, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &backup3 );
    //glGetVertexAttribIiv(4, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &backup4 );
    //glGetVertexAttribIiv(5, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &backup5 );
    //glGetVertexAttribIiv(6, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &backup6 );
    //glGetVertexAttribIiv(7, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &backup7 );
    //glGetVertexAttribIiv(8, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &backup8 );
    //glGetVertexAttribIiv(9, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &backup9 );
    //glGetVertexAttribIiv(10, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &backup10 );
    //glGetVertexAttribIiv(11, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &backup11 );
    //glGetVertexAttribIiv(12, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &backup12 );
    //glGetVertexAttribIiv(13, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &backup13 );
    //glGetVertexAttribIiv(14, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &backup14 );
    //glGetVertexAttribIiv(15, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &backup15 );
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(2);
    glDisableVertexAttribArray(3);
    glDisableVertexAttribArray(4);
    glDisableVertexAttribArray(5);
    glDisableVertexAttribArray(6);
    glDisableVertexAttribArray(7);
    glDisableVertexAttribArray(8);
    glDisableVertexAttribArray(9);
    glDisableVertexAttribArray(10);
    glDisableVertexAttribArray(11);
    glDisableVertexAttribArray(12);
    glDisableVertexAttribArray(13);
    glDisableVertexAttribArray(14);
    glDisableVertexAttribArray(15);

    glDisable(GL_ALPHA_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);

    glEnable(GL_BLEND);
    glBlendColor(1, 1, 1, 1);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBlendEquation(GL_FUNC_ADD);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, m_width, 0, m_height, -10000, 10000);

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);

    //glStencilFunc( GL_GEQUAL, 253, -1 );
    //glAlphaFunc(GL_GEQUAL, 0);

}

void RocketRender::FinishGLState()
{
    // The fixed-function arrays we draw with point into our own frame memory. Nothing in togl turns them
    // off (it only resets the generic attribs), and Mesa's glthread uploads every enabled client array for
    // the whole vertex range of each later draw, whether the shader reads it or not: togl's next big draw
    // then copies e.g. 49151 * sizeof(Rml::Vertex) bytes from our ~30 KB vertex buffer and segfaults.
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(4, GL_FLOAT, 0, nullptr);
    glColorPointer(4, GL_FLOAT, 0, nullptr);
    glTexCoordPointer(4, GL_FLOAT, 0, nullptr);
    glDisable(GL_TEXTURE_2D);
}

void RocketRender::RenderGeometry( Rml::Vertex *vertices, int num_vertices, int *indices, int num_indices,
                                   Rml::TextureHandle texture, const Rml::Vector2f &translation )
{
    if( m_mode == MODE_IMMEDIATE )
    {
        if( GL_RenderGeometry( vertices, indices, num_indices, texture, translation.x, translation.y ) )
            m_curGeometry++;
    }
    else if( m_mode == MODE_RECORD )
    {
        m_curGeometry++;
        Frame_t &f = *m_pRecording;
        DrawCmd_t cmd = {};
        cmd.type = DrawCmd_t::GEOMETRY;
        cmd.texture = texture;
        cmd.tx = translation.x;
        cmd.ty = translation.y;
        cmd.firstVertex = (unsigned)f.vertices.size();
        cmd.numVertices = (unsigned)num_vertices;
        cmd.firstIndex = (unsigned)f.indices.size();
        cmd.numIndices = (unsigned)num_indices;
        f.vertices.insert( f.vertices.end(), vertices, vertices + num_vertices );
        f.indices.insert( f.indices.end(), indices, indices + num_indices );
        f.cmds.push_back( cmd );
    }
}

bool RocketRender::GL_RenderGeometry( const Rml::Vertex *vertices, const int *indices, int num_indices,
                                      Rml::TextureHandle texture, float tx, float ty )
{
    GLuint glTexture = 0;
    if( texture )
    {
        auto it = m_glTextures.find( texture );
        if( it == m_glTextures.end() )
        {
            // already released (stale frame) or never created
            m_statGeomSkippedTex.fetch_add( 1, std::memory_order_relaxed );
            return false;
        }
        glTexture = it->second;
    }

    glPushMatrix();

    glTranslatef(tx, ty, 0);

    glVertexPointer(2, GL_FLOAT, sizeof(Rml::Vertex), &vertices[0].position);
    glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Rml::Vertex), &vertices[0].colour);

    if (!texture)
    {
        glDisable(GL_TEXTURE_2D);
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    }
    else
    {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, glTexture);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glTexCoordPointer(2, GL_FLOAT, sizeof(Rml::Vertex), &vertices[0].tex_coord);
    }

    glDrawElements(GL_TRIANGLES, num_indices, GL_UNSIGNED_INT, indices);

    glPopMatrix();
    return true;
}


Rml::CompiledGeometryHandle RocketRender::CompileGeometry(Rml::Vertex *vertices, int num_vertices, int *indices, int num_indices, Rml::TextureHandle texture)
{
    return 0;
}

// Called by RmlUi when it wants to enable or disable scissoring to clip content.
void RocketRender::EnableScissorRegion(bool enable)
{
    if( m_mode == MODE_IMMEDIATE )
    {
        GL_EnableScissorRegion( enable );
    }
    else if( m_mode == MODE_RECORD )
    {
        DrawCmd_t cmd = {};
        cmd.type = DrawCmd_t::SCISSOR_ENABLE;
        cmd.x = enable ? 1 : 0;
        m_pRecording->cmds.push_back( cmd );
    }
}

void RocketRender::GL_EnableScissorRegion(bool enable)
{
    if (enable) {
        if (!m_transformEnabled) {
            glEnable(GL_SCISSOR_TEST);
            glDisable(GL_STENCIL_TEST);
        } else {
            glDisable(GL_SCISSOR_TEST);
            glEnable(GL_STENCIL_TEST);
        }
    } else {
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_STENCIL_TEST);
    }
}

// Called by RmlUi when it wants to change the scissor region.
void RocketRender::SetScissorRegion(int x, int y, int width, int height)
{
    if( m_mode == MODE_IMMEDIATE )
    {
        GL_SetScissorRegion( x, y, width, height );
    }
    else if( m_mode == MODE_RECORD )
    {
        DrawCmd_t cmd = {};
        cmd.type = DrawCmd_t::SCISSOR_RECT;
        cmd.x = x; cmd.y = y; cmd.w = width; cmd.h = height;
        m_pRecording->cmds.push_back( cmd );
    }
}

void RocketRender::GL_SetScissorRegion(int x, int y, int width, int height)
{
    if (!m_transformEnabled) {
        glScissor(x, y, width, height);
    } else {
        // clear the stencil buffer
        glStencilMask(GLuint(-1));
        glClear(GL_STENCIL_BUFFER_BIT);

        // fill the stencil buffer
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glDepthMask(GL_FALSE);
        glStencilFunc(GL_NEVER, 1, GLuint(-1));
        glStencilOp(GL_REPLACE, GL_KEEP, GL_KEEP);

        float fx = (float)x;
        float fy = (float)y;
        float fwidth = (float)width;
        float fheight = (float)height;

        // draw transformed quad
        GLfloat vertices[] = {
                fx, fy, 0,
                fx, fy + fheight, 0,
                fx + fwidth, fy + fheight, 0,
                fx + fwidth, fy, 0
        };
        glDisableClientState(GL_COLOR_ARRAY);
        glVertexPointer(3, GL_FLOAT, 0, vertices);
        GLushort indices[] = { 1, 2, 0, 3 };
        glDrawElements(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_SHORT, indices);
        glEnableClientState(GL_COLOR_ARRAY);

        // prepare for drawing the real thing
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthMask(GL_TRUE);
        glStencilMask(0);
        glStencilFunc(GL_EQUAL, 1, GLuint(-1));
    }
}

// Set to byte packing, or the compiler will expand our struct, which means it won't read correctly from file
#pragma pack(1)
struct TGAHeader
{
    char  idLength;
    char  colourMapType;
    char  dataType;
    short int colourMapOrigin;
    short int colourMapLength;
    char  colourMapDepth;
    short int xOrigin;
    short int yOrigin;
    short int width;
    short int height;
    char  bitsPerPixel;
    char  imageDescriptor;
};
// Restore packing
#pragma pack()

bool RocketRender::LoadTexture(Rml::TextureHandle &texture_handle, Rml::Vector2i &texture_dimensions, const Rml::String &source)
{
    Rml::FileInterface* file_interface = Rml::GetFileInterface();
    Rml::FileHandle file_handle = file_interface->Open(source);
    if (!file_handle)
    {
        return false;
    }

    file_interface->Seek(file_handle, 0, SEEK_END);
    size_t buffer_size = file_interface->Tell(file_handle);
    file_interface->Seek(file_handle, 0, SEEK_SET);

    RMLUI_ASSERTMSG(buffer_size > sizeof(TGAHeader), "Texture file size is smaller than TGAHeader, file must be corrupt or otherwise invalid");
    if(buffer_size <= sizeof(TGAHeader))
    {
        file_interface->Close(file_handle);
        return false;
    }

    char* buffer = new char[buffer_size];
    file_interface->Read(buffer, buffer_size, file_handle);
    file_interface->Close(file_handle);

    TGAHeader header;
    memcpy(&header, buffer, sizeof(TGAHeader));

    int color_mode = header.bitsPerPixel / 8;
    int image_size = header.width * header.height * 4; // We always make 32bit textures

    if (header.dataType != 2)
    {
        Rml::Log::Message(Rml::Log::LT_ERROR, "Only 24/32bit uncompressed TGAs are supported.");
        return false;
    }

    // Ensure we have at least 3 colors
    if (color_mode < 3)
    {
        Rml::Log::Message(Rml::Log::LT_ERROR, "Only 24 and 32bit textures are supported");
        return false;
    }

    const char* image_src = buffer + sizeof(TGAHeader);
    unsigned char* image_dest = new unsigned char[image_size];

    // Targa is BGR, swap to RGB and flip Y axis
    for (long y = 0; y < header.height; y++)
    {
        long read_index = y * header.width * color_mode;
        long write_index = ((header.imageDescriptor & 32) != 0) ? read_index : (header.height - y - 1) * header.width * color_mode;
        for (long x = 0; x < header.width; x++)
        {
            image_dest[write_index] = image_src[read_index+2];
            image_dest[write_index+1] = image_src[read_index+1];
            image_dest[write_index+2] = image_src[read_index];
            if (color_mode == 4)
                image_dest[write_index+3] = image_src[read_index+3];
            else
                image_dest[write_index+3] = 255;

            write_index += 4;
            read_index += color_mode;
        }
    }

    texture_dimensions.x = header.width;
    texture_dimensions.y = header.height;

    bool success = GenerateTexture(texture_handle, image_dest, texture_dimensions);

    delete [] image_dest;
    delete [] buffer;

    return success;
}

bool RocketRender::GenerateTexture(Rml::TextureHandle &texture_handle, const Rml::byte *source, const Rml::Vector2i &source_dimensions)
{
    if( source_dimensions.x <= 0 || source_dimensions.y <= 0 )
        return false;

    texture_handle = m_nextTexture++;
    m_statTexCreated++;

    if( m_mode == MODE_IMMEDIATE )
    {
        GL_CreateTexture( texture_handle, source, source_dimensions.x, source_dimensions.y );
        return true;
    }

    TextureOp_t op;
    op.create = true;
    op.handle = texture_handle;
    op.width = source_dimensions.x;
    op.height = source_dimensions.y;
    op.pixels.assign( source, source + (size_t)source_dimensions.x * source_dimensions.y * 4 );
    op.serial = 0;
    QueueTextureOp( std::move( op ) );
    return true;
}

void RocketRender::ReleaseTexture(Rml::TextureHandle texture)
{
    m_statTexReleased++;
    if( m_mode == MODE_IMMEDIATE )
    {
        GL_ReleaseTexture( texture );
        return;
    }

    TextureOp_t op;
    op.create = false;
    op.handle = texture;
    op.width = op.height = 0;
    op.serial = m_frameSerial;   // frames up to this one may still draw with it
    QueueTextureOp( std::move( op ) );
}

void RocketRender::GL_CreateTexture( Rml::TextureHandle handle, const unsigned char *pixels, int width, int height )
{
    GLuint texture_id = 0;
    glGenTextures(1, &texture_id);
    if (texture_id == 0)
    {
        fprintf(stdout,"Failed to generate textures\n");
        return;
    }

    glBindTexture(GL_TEXTURE_2D, texture_id);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    m_glTextures[handle] = texture_id;
    m_statGLTexCreated.fetch_add( 1, std::memory_order_relaxed );
    m_statLiveTextures.store( (unsigned)m_glTextures.size(), std::memory_order_relaxed );
}

void RocketRender::GL_ReleaseTexture( Rml::TextureHandle handle )
{
    auto it = m_glTextures.find( handle );
    if( it == m_glTextures.end() )
        return;
    GLuint texture_id = it->second;
    glDeleteTextures(1, &texture_id);
    m_glTextures.erase( it );
    m_statGLTexReleased.fetch_add( 1, std::memory_order_relaxed );
    m_statLiveTextures.store( (unsigned)m_glTextures.size(), std::memory_order_relaxed );
}

//-----------------------------------------------------------------------------
// rocketui_render_stats
//-----------------------------------------------------------------------------
std::string RocketRender::GetStatsText()
{
    enum { REC, OVERW, IMM, TEXC, TEXR, REP, REPNEW, REPWRONG, REPZERO, DRAWN, SKIPTEX, GLTEXC, GLTEXR, NUM };
    uint64_t now[NUM];
    now[REC] = m_statRecorded;          now[OVERW] = m_statOverwritten;     now[IMM] = m_statImmediate;
    now[TEXC] = m_statTexCreated;       now[TEXR] = m_statTexReleased;
    now[REP] = m_statReplays.load();    now[REPNEW] = m_statReplaysNew.load();
    now[REPWRONG] = m_statReplaysWrongCtx.load(); now[REPZERO] = m_statReplaysZero.load();
    now[DRAWN] = m_statGeomDrawn.load(); now[SKIPTEX] = m_statGeomSkippedTex.load();
    now[GLTEXC] = m_statGLTexCreated.load(); now[GLTEXR] = m_statGLTexReleased.load();

    uint64_t d[NUM];
    for( int i = 0; i < NUM; i++ )
        d[i] = now[i] - m_statLast.v[i];

    unsigned pending;
    {
        std::lock_guard<std::mutex> lock( m_mutex );
        pending = (unsigned)m_textureOps.size();
    }
    auto mm = []( unsigned mn, unsigned mx ) -> std::string {
        if( mn == UINT_MAX ) return std::string( "-" );
        return std::to_string( mn ) + ".." + std::to_string( mx );
    };
    const unsigned repMin = m_statReplayDrawnMin.load(), repMax = m_statReplayDrawnMax.load();

    char buf[1024];
    snprintf( buf, sizeof( buf ),
        "rocketui_render_stats (since last call | total)\n"
        "  record (main thread):   frames %llu | %llu   overwritten before replay %llu | %llu\n"
        "                          geometry/frame %s (last %u)   visible docs %s (last %u)\n"
        "  replay (render thread): replays %llu | %llu   with new frame %llu   wrong context %llu | %llu   drew nothing %llu | %llu\n"
        "                          drawn/replay %s   skipped (no texture) %llu | %llu   lag max %u frames   last serial %u (recorded %u)\n"
        "  immediate (main):       renders %llu | %llu   geometry/render %s\n"
        "  textures:               created %llu | %llu   released %llu | %llu   GL created %llu   GL released %llu   live %u   pending ops %u\n",
        (unsigned long long)d[REC], (unsigned long long)now[REC], (unsigned long long)d[OVERW], (unsigned long long)now[OVERW],
        mm( m_statRecGeomMin, m_statRecGeomMax ).c_str(), m_statRecGeomLast, mm( m_statDocsMin, m_statDocsMax ).c_str(), m_statDocsLast,
        (unsigned long long)d[REP], (unsigned long long)now[REP], (unsigned long long)d[REPNEW],
        (unsigned long long)d[REPWRONG], (unsigned long long)now[REPWRONG], (unsigned long long)d[REPZERO], (unsigned long long)now[REPZERO],
        mm( repMin, repMax ).c_str(), (unsigned long long)d[SKIPTEX], (unsigned long long)now[SKIPTEX], m_statLagMax.load(),
        m_statReplaySerial.load(), m_frameSerial,
        (unsigned long long)d[IMM], (unsigned long long)now[IMM], mm( m_statImmGeomMin, m_statImmGeomMax ).c_str(),
        (unsigned long long)d[TEXC], (unsigned long long)now[TEXC], (unsigned long long)d[TEXR], (unsigned long long)now[TEXR],
        (unsigned long long)now[GLTEXC], (unsigned long long)now[GLTEXR], m_statLiveTextures.load(), pending );
    for( int i = 0; i < NUM; i++ )
        m_statLast.v[i] = now[i];
    ResetIntervalStats();
    return std::string( buf );
}

void RocketRender::SetTransform(const Rml::Matrix4f *transform)
{
    float columnMajor[16];
    if (transform)
    {
        // Same conversion as before: GL wants column-major.
        if (std::is_same<Rml::Matrix4f, Rml::ColumnMajorMatrix4f>::value)
        {
            memcpy( columnMajor, transform->data(), sizeof( columnMajor ) );
        }
        else
        {
            const Rml::Matrix4f transposed = transform->Transpose();
            memcpy( columnMajor, transposed.data(), sizeof( columnMajor ) );
        }
    }

    if( m_mode == MODE_IMMEDIATE )
    {
        GL_SetTransform( transform ? columnMajor : nullptr );
    }
    else if( m_mode == MODE_RECORD )
    {
        Frame_t &f = *m_pRecording;
        DrawCmd_t cmd = {};
        cmd.type = DrawCmd_t::TRANSFORM;
        cmd.x = transform ? 1 : 0;
        if( transform )
        {
            cmd.matrix = (unsigned)f.matrices.size();
            f.matrices.insert( f.matrices.end(), columnMajor, columnMajor + 16 );
        }
        f.cmds.push_back( cmd );
    }
}

void RocketRender::GL_SetTransform( const float *columnMajor )
{
    m_transformEnabled = columnMajor != nullptr;

    if (columnMajor)
        glLoadMatrixf(columnMajor);
    else
        glLoadIdentity();
}
