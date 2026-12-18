#ifndef KISAKSTRIKE_ROCKETRENDER_H
#define KISAKSTRIKE_ROCKETRENDER_H

#include <RmlUi/Core/RenderInterface.h>

#include <atomic>
#include <climits>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace Rml { class Context; }

//-----------------------------------------------------------------------------
// RmlUi render interface (fixed-function GL).
//
// With the queued material system, RocketUI's HUD/menu render calls are executed on the
// material system's render thread, while game code changes the RmlUi documents (and
// RmlUi::Context::Update() rebuilds their geometry) on the main thread. Rendering an RmlUi
// context from the render thread therefore raced with the main thread: RmlUi's vertex and
// index arrays were handed to glDrawElements while being rebuilt, and the HUD flickered or
// vanished under load (e.g. many physics props).
//
// RmlUi is now only ever touched by the main thread:
//   - Record mode: RocketUIImpl::RunFrame() renders the current context into a command list
//     (copies of vertices/indices, scissor, transforms) and publishes it; the render thread
//     replays the latest published list with Replay().
//   - Immediate mode: when the render call itself runs on the main thread (synchronous material
//     system, level loading), the context is rendered straight to GL as before.
//   - Textures get handles at once; the GL textures are created/deleted on whichever thread
//     owns GL, before the draws that use them. A release is applied only once no list that
//     may still reference the texture can be replayed.
//-----------------------------------------------------------------------------
class RocketRender : public Rml::RenderInterface
{
private:
    void        *m_glContext;
    int         m_width;
    int         m_height;
    bool        m_transformEnabled;

    enum Mode_t { MODE_DEFER, MODE_RECORD, MODE_IMMEDIATE };
    Mode_t      m_mode;     // main thread only

    struct DrawCmd_t
    {
        enum Type_t { GEOMETRY, SCISSOR_ENABLE, SCISSOR_RECT, TRANSFORM } type;
        int         x, y, w, h;            // SCISSOR_RECT; x = enable for SCISSOR_ENABLE; x = has matrix for TRANSFORM
        Rml::TextureHandle texture;        // GEOMETRY
        float       tx, ty;                // GEOMETRY translation
        unsigned    firstVertex, numVertices, firstIndex, numIndices;   // GEOMETRY
        unsigned    matrix;                // TRANSFORM: offset into m_matrices
    };
    struct Frame_t
    {
        Rml::Context              *ctx = nullptr;
        unsigned                   serial = 0;
        std::vector<Rml::Vertex>   vertices;
        std::vector<int>           indices;
        std::vector<float>         matrices;    // 16 floats each, column-major
        std::vector<DrawCmd_t>     cmds;
        void Clear() { ctx = nullptr; serial = 0; vertices.clear(); indices.clear(); matrices.clear(); cmds.clear(); }
    };
    struct TextureOp_t
    {
        bool                       create;      // false = release
        Rml::TextureHandle         handle;
        int                        width, height;
        std::vector<unsigned char> pixels;      // create: RGBA8
        unsigned                   serial;      // release: frames with a higher serial no longer use it
    };

    // Triple buffer: main thread records into m_pRecording, publishes by swapping with
    // m_pPublished; the GL thread swaps m_pPublished into m_pRendering when a new one exists.
    Frame_t     m_frames[3];
    Frame_t    *m_pRecording;
    Frame_t    *m_pPublished;
    Frame_t    *m_pRendering;
    bool        m_bPublishedNew;
    unsigned    m_frameSerial;                  // main thread: serial of the last frame begun

    std::mutex                 m_mutex;         // guards m_pPublished/m_bPublishedNew/m_textureOps
    std::vector<TextureOp_t>   m_textureOps;
    std::vector<TextureOp_t>   m_textureOpsWork; // GL thread scratch
    Rml::TextureHandle         m_nextTexture;    // main thread
    std::unordered_map<Rml::TextureHandle, unsigned> m_glTextures;   // GL thread: handle -> GL name

    //---- rocketui_render_stats --------------------------------------------------------------
    // Main thread only
    uint64_t    m_statRecorded, m_statOverwritten, m_statImmediate, m_statTexCreated, m_statTexReleased;
    unsigned    m_statRecGeomMin, m_statRecGeomMax, m_statRecGeomLast;
    unsigned    m_statDocsMin, m_statDocsMax, m_statDocsLast;
    unsigned    m_statImmGeomMin, m_statImmGeomMax;
    unsigned    m_curGeometry;              // geometry count of the render in progress (record/immediate)
    struct StatSnapshot_t { uint64_t v[16]; } m_statLast;   // totals at the previous print
    // Written by the GL thread
    std::atomic<uint64_t> m_statReplays, m_statReplaysNew, m_statReplaysWrongCtx, m_statReplaysZero,
                          m_statGeomDrawn, m_statGeomSkippedTex, m_statGLTexCreated, m_statGLTexReleased;
    std::atomic<unsigned> m_statReplayDrawnMin, m_statReplayDrawnMax, m_statLagMax, m_statLiveTextures, m_statPendingOps;
    std::atomic<unsigned> m_statReplaySerial;

    static unsigned CountVisibleDocuments( Rml::Context *ctx );
    void        ResetIntervalStats();

    void        QueueTextureOp( TextureOp_t &&op );
    void        RunTextureOps( unsigned replaySerial, bool bAll );

    // GL implementations (GL thread)
    bool        GL_RenderGeometry( const Rml::Vertex *vertices, const int *indices, int num_indices, Rml::TextureHandle texture, float tx, float ty );
    void        GL_EnableScissorRegion( bool enable );
    void        GL_SetScissorRegion( int x, int y, int width, int height );
    void        GL_SetTransform( const float *columnMajor );
    void        GL_CreateTexture( Rml::TextureHandle handle, const unsigned char *pixels, int width, int height );
    void        GL_ReleaseTexture( Rml::TextureHandle handle );

    /** singleton support **/
public:
    static RocketRender m_Instance;
public:
    RocketRender();

    void PrepareGLState();
    /// Undo the client-array state PrepareGLState()/GL_RenderGeometry() leave behind; call before
    /// togl's RestoreGLState(), which doesn't know about the fixed-function arrays.
    void FinishGLState();

    /// Main thread: render ctx into a command list for Replay().
    void RecordFrame( Rml::Context *ctx );
    /// GL thread (not the main thread): replay the latest recorded list if it is for ctx.
    void Replay( Rml::Context *ctx );
    /// Main thread holding GL: render ctx directly.
    void RenderImmediate( Rml::Context *ctx );
    /// Main thread: render statistics (totals and change since the previous call) as text;
    /// starts a new interval for the min/max values.
    std::string GetStatsText();

    /// Called by RmlUi when it wants to render geometry that it does not wish to optimise.
    void RenderGeometry(Rml::Vertex* vertices, int num_vertices, int* indices, int num_indices, Rml::TextureHandle texture, const Rml::Vector2f& translation) override;
    /// Called by RmlUi when it wants to compile geometry it believes will be static for the forseeable future.
    /// If supported, this should return a handle to an optimised, application-specific version of the data. If
    /// not, do not override the function or return zero; the simpler RenderGeometry() will be called instead.
    virtual Rml::CompiledGeometryHandle CompileGeometry(Rml::Vertex* vertices, int num_vertices, int* indices, int num_indices, Rml::TextureHandle texture) override;
    /// Called by RmlUi when it wants to enable or disable scissoring to clip content.
    void EnableScissorRegion(bool enable) override;
    /// Called by RmlUi when it wants to change the scissor region.
    void SetScissorRegion(int x, int y, int width, int height) override;
    /// Called by RmlUi when a texture is required by the library.
    bool LoadTexture(Rml::TextureHandle& texture_handle, Rml::Vector2i& texture_dimensions, const Rml::String& source) override;
    /// Called by RmlUi when a texture is required to be built from an internally-generated sequence of pixels.
    /// @param[out] texture_handle The handle to write the texture handle for the generated texture to.
    /// @param[in] source The raw 8-bit texture data. Each pixel is made up of four 8-bit values, indicating red, green, blue and alpha in that order.
    /// @param[in] source_dimensions The dimensions, in pixels, of the source data.
    /// @return True if the texture generation succeeded and the handle is valid, false if not.
    virtual bool GenerateTexture(Rml::TextureHandle& texture_handle, const Rml::byte* source, const Rml::Vector2i& source_dimensions) override;
    /// Called by RmlUi when a loaded texture is no longer required.
    /// @param texture The texture handle to release.
    virtual void ReleaseTexture(Rml::TextureHandle texture) override;
    /// Called by RmlUi when it wants to set the current transform matrix to a new matrix.
    virtual void SetTransform(const Rml::Matrix4f *transform) override;

    /** Local Methods **/
    inline void SetScreenSize( int width, int height )
    {
        m_width = width;
        m_height = height;
    }
    inline void SetContext( void *context )
    {
        m_glContext = context;
    }
};



#endif //KISAKSTRIKE_ROCKETRENDER_H
