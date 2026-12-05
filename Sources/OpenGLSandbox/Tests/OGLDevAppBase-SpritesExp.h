#pragma once

#include <chrono>

#include "OGLDevAssimp.h"
#include "OGLDevBaseMesh.h"
#include "OGLDevCamera.h"
#include "OGLDevCommon.h"
#include "OGLDevMath.h"
#include "OGLDevLighting.h"

#include "App/SandboxApp.h"
#include "Assets/ImageLoader.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/Sampler.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/Texture2D.h"
#include "Render/OpenGL/VertexArray.h"

#define POSITION_LOCATION 0
#define PRIM_ID_LOCATION  1

#define NUM_VERTICES 6

namespace Eugenix
{
    class QuadArray
    {
    public:
        QuadArray(uint32_t MaxNumQuads)
        {
            m_maxNumQuads = MaxNumQuads;

            glGenVertexArrays(1, &m_VAO);

            glBindVertexArray(m_VAO);

            glGenBuffers(ARRAY_SIZE_IN_ELEMENTS(m_Buffers), m_Buffers);

            CreateVertexBuffer();

            CreateQuadIDBuffer();

            // Make sure the VAO is not changed from the outside
            glBindVertexArray(0);
        }

        ~QuadArray() {}

        void Render(uint32_t NumQuads = 0)
        {
            assert(NumQuads <= m_maxNumQuads);

            if (NumQuads == 0)
            {
                NumQuads = m_maxNumQuads;
            }

            glBindVertexArray(m_VAO);

            glDrawArrays(GL_TRIANGLES, 0, NumQuads * NUM_VERTICES);

            glBindVertexArray(0);
        }

    private:

        void CreateVertexBuffer()
        {
            glm::vec2 vertices[] = { glm::vec2(0.0f, 0.0f),   // bottom left
                        glm::vec2(0.0f, 1.0f),   // top left
                        glm::vec2(1.0f, 1.0f),   // top right
                        glm::vec2(0.0f, 0.0f),   // bottom left
                        glm::vec2(1.0f, 1.0f),   // top right
                        glm::vec2(1.0f, 0.0f) }; // bottom right

            std::vector<glm::vec2> vertices_vec;
            vertices_vec.resize(m_maxNumQuads * NUM_VERTICES);


            for (uint32_t i = 0; i < m_maxNumQuads; i++)
            {
                for (int j = 0; j < NUM_VERTICES; j++)
                {
                    vertices_vec[i * NUM_VERTICES + j] = vertices[j];
                }
            }

            glBindBuffer(GL_ARRAY_BUFFER, m_Buffers[POS_VB]);
            glBufferData(GL_ARRAY_BUFFER, vertices_vec.size() * sizeof(glm::vec2), &vertices_vec[0], GL_STATIC_DRAW);
            glEnableVertexAttribArray(POSITION_LOCATION);
            glVertexAttribPointer(POSITION_LOCATION, 2, GL_FLOAT, GL_FALSE, 0, 0);
        }
        void CreateQuadIDBuffer()
        {
            std::vector<GLuint> quad_id_vec;
            quad_id_vec.resize(m_maxNumQuads * NUM_VERTICES);

            for (uint32_t i = 0; i < m_maxNumQuads; i++)
            {
                for (int j = 0; j < NUM_VERTICES; j++)
                {
                    quad_id_vec[i * NUM_VERTICES + j] = i;
                }
            }

            glBindBuffer(GL_ARRAY_BUFFER, m_Buffers[QUAD_ID_VB]);
            glBufferData(GL_ARRAY_BUFFER, quad_id_vec.size() * sizeof(GLuint), &quad_id_vec[0], GL_STATIC_DRAW);
            glEnableVertexAttribArray(PRIM_ID_LOCATION);
            glVertexAttribIPointer(PRIM_ID_LOCATION, 1, GL_UNSIGNED_INT, 0, 0);
        }

        enum BUFFER_TYPE
        {
            POS_VB = 0,
            QUAD_ID_VB = 1,
            NUM_BUFFERS = 2
        };

        uint32_t m_maxNumQuads = 0;
        GLuint m_VAO = -1;
        GLuint m_Buffers[NUM_BUFFERS] = { 0 };
    };

    class SpriteBatch
    {
    public:

        struct SpriteInfo
        {
            uint32_t PixelX = 0;
            uint32_t PixelY = 0;
            uint32_t SpriteRow = 0;    // Sprite location in the sprite sheet - row
            uint32_t SpriteCol = 0;    // Sprite location in the sprite sheet - col
            uint32_t SpriteWidth = 0;
        };

        SpriteBatch(const Assets::ImageData& imageData, uint32_t NumSpritesX, uint32_t NumSpritesY, uint32_t WindowWidth, uint32_t WindowHeight)
        {
            m_numSpritesX = (float)NumSpritesX;
            m_numSpritesY = (float)NumSpritesY;
            m_windowWidth = (float)WindowWidth;
            m_windowHeight = (float)WindowHeight;
            m_windowAR = m_windowHeight / m_windowWidth;

            uint32_t NumSprites = NumSpritesX * NumSpritesY;
            m_pQuads = new QuadArray(NumSprites);

            InitSpriteSheet(imageData);

            InitSpriteTech();

            CalcSpriteInfo(imageData.width, imageData.height);
        }

#define SPRITE_TECH_MAX_QUADS 100

        void Render(const std::vector<SpriteInfo>& sprites)
        {
            m_spriteTech.Bind();

            assert(sprites.size() < SPRITE_TECH_MAX_QUADS);

            float NDCX, NDCY;

            for (int SpriteIndex = 0; SpriteIndex < sprites.size(); SpriteIndex++) {

                const SpriteInfo& Info = sprites[SpriteIndex];

                ScreenPosToNDC((float)Info.PixelX, (float)Info.PixelY, NDCX, NDCY);

                float TileWidthNDC = m_ndcPixelX * Info.SpriteWidth;
                float TileHeightNDC = TileWidthNDC / m_spriteAspectRatio;

                float UBase = (float)Info.SpriteCol * m_texUSize;
                float VBase = (float)Info.SpriteRow * m_texVSize;

                //m_spriteTech.SetQuad(SpriteIndex,
                //    NDCX, NDCY, TileWidthNDC, TileHeightNDC,
                //    UBase, VBase, m_texUSize, m_texVSize);
                glm::vec2* pBasePos = (glm::vec2*)(m_quadInfoBuffer + m_quadInfoOffsets.BasePos);
                glm::vec2* pWidthHeight = (glm::vec2*)(m_quadInfoBuffer + m_quadInfoOffsets.WidthHeight);
                glm::vec2* pTexCoords = (glm::vec2*)(m_quadInfoBuffer + m_quadInfoOffsets.TexCoords);
                glm::vec2* pTexWidthHeight = (glm::vec2*)(m_quadInfoBuffer + m_quadInfoOffsets.TexWidthHeight);

                pBasePos[SpriteIndex].x = NDCX;
                pBasePos[SpriteIndex].y = NDCY;
                pWidthHeight[SpriteIndex].x = TileWidthNDC;
                pWidthHeight[SpriteIndex].y = TileHeightNDC;
                pTexCoords[SpriteIndex].x = UBase;
                pTexCoords[SpriteIndex].y = VBase;
                pTexWidthHeight[SpriteIndex].x = m_texUSize;
                pTexWidthHeight[SpriteIndex].y = m_texVSize;
            }

            UpdateProgram();

            m_pSpriteSheet.Bind(0);
            m_pQuads->Render((int)sprites.size());
        }

        Render::OpenGL::Buffer m_uniformBuffer;

        void UpdateProgram()
        {
            m_uniformBuffer.Update({ m_quadInfoBuffer, (size_t)m_blockSize });
        }

        void RenderAll()
        {
            m_spriteTech.Bind();

            for (uint32_t h = 0; h < (uint32_t)m_numSpritesY; h++)
            {
                for (uint32_t w = 0; w < (uint32_t)m_numSpritesX; w++)
                {
                    uint32_t TileIndex = h * (uint32_t)m_numSpritesX + w;

                    float PosX = w * m_tileWidthInPixels;
                    float PosY = h * m_tileHeightInPixels;

                    float NDCX, NDCY;
                    ScreenPosToNDC(PosX, PosY, NDCX, NDCY);

                    float UBase = w * m_texUSize;
                    float VBase = h * m_texVSize;

                    //m_spriteTech.SetQuad(TileIndex,
                    //    NDCX, NDCY, m_tileWidthNDC, m_tileHeightNDC,
                    //    UBase, VBase, m_texUSize, m_texVSize);
                    glm::vec2* pBasePos = (glm::vec2*)(m_quadInfoBuffer + m_quadInfoOffsets.BasePos);
                    glm::vec2* pWidthHeight = (glm::vec2*)(m_quadInfoBuffer + m_quadInfoOffsets.WidthHeight);
                    glm::vec2* pTexCoords = (glm::vec2*)(m_quadInfoBuffer + m_quadInfoOffsets.TexCoords);
                    glm::vec2* pTexWidthHeight = (glm::vec2*)(m_quadInfoBuffer + m_quadInfoOffsets.TexWidthHeight);

                    pBasePos[TileIndex].x = NDCX;
                    pBasePos[TileIndex].y = NDCY;
                    pWidthHeight[TileIndex].x = m_tileWidthNDC;
                    pWidthHeight[TileIndex].y = m_tileHeightNDC;
                    pTexCoords[TileIndex].x = UBase;
                    pTexCoords[TileIndex].y = VBase;
                    pTexWidthHeight[TileIndex].x = m_texUSize;
                    pTexWidthHeight[TileIndex].y = m_texVSize;
                }
            }

            UpdateProgram();
            m_pSpriteSheet.Bind(0);
            m_pQuads->Render();
        }

    private:

        void InitSpriteSheet(const Assets::ImageData& imageData)
        {
            m_pSpriteSheet.Create();
            m_pSpriteSheet.Upload(imageData);
        }

#define SPRITE_BUFFER_BINDING 0

        void InitSpriteTech()
        {
            m_spriteTech = MakeProgramFromFiles("Shaders/sprite.vert", "Shaders/sprite.frag");
            m_spriteTech.SetUniform("gSampler", 0);

            GLuint BlockIndex = glGetUniformBlockIndex(m_spriteTech.NativeHandle(), "QuadInfo");
            assert(BlockIndex != GL_INVALID_INDEX);

            glUniformBlockBinding(m_spriteTech.NativeHandle(), BlockIndex, SPRITE_BUFFER_BINDING);
            glBindBufferBase(GL_UNIFORM_BUFFER, SPRITE_BUFFER_BINDING, m_uniformBuffer.NativeHandle());
            printf("BlockIndex %d\n", BlockIndex);

            glGetActiveUniformBlockiv(m_spriteTech.NativeHandle(), BlockIndex, GL_UNIFORM_BLOCK_DATA_SIZE, &m_blockSize);

            printf("Size %d\n", m_blockSize);

            m_quadInfoBuffer = (GLubyte*)malloc(m_blockSize);

            const GLchar* Names[] = { "BasePos", "WidthHeight", "TexCoords", "TexWidthHeight" };
            GLuint Indices[4] = { 0 };
            glGetUniformIndices(m_spriteTech.NativeHandle(), 4, Names, Indices);

            GLint Offsets[4];
            glGetActiveUniformsiv(m_spriteTech.NativeHandle(), 4, Indices, GL_UNIFORM_OFFSET, Offsets);

            m_quadInfoOffsets.BasePos = Offsets[0];
            m_quadInfoOffsets.WidthHeight = Offsets[1];
            m_quadInfoOffsets.TexCoords = Offsets[2];
            m_quadInfoOffsets.TexWidthHeight = Offsets[3];

            for (uint32_t i = 0; i < 4; i++)
            {
                printf("%s: %d %d\n", Names[i], Indices[i], Offsets[i]);
            }

            m_uniformBuffer.Create();
            m_uniformBuffer.Storage({ m_quadInfoBuffer, (size_t)m_blockSize }, GL_DYNAMIC_STORAGE_BIT);
            m_uniformBuffer.Bind(Render::BufferTarget::UBO, Render::BufferBinding::Transform);
        }

        void CalcSpriteInfo(int ImageWidth, int ImageHeight)
        {
            float SpriteWidth = (float)ImageWidth / m_numSpritesX;
            float SpriteHeight = (float)ImageHeight / m_numSpritesY;

            m_spriteAspectRatio = SpriteHeight / SpriteWidth;

            m_texUSize = 1.0f / m_numSpritesX;
            m_texVSize = 1.0f / m_numSpritesY;

            m_ndcPixelX = 2.0f / m_windowWidth;
            m_ndcPixelY = 2.0f / m_windowHeight;

            m_tileHeightInPixels = 0.0f;
            m_tileWidthInPixels = 0.0f;

            float ImageWidthToWindowWidthRatio = ImageWidth / m_windowWidth;
            float ImageHeightToWindowHeightRatio = ImageHeight / m_windowHeight;

            if (ImageWidthToWindowWidthRatio < ImageHeightToWindowHeightRatio)
            {
                m_tileHeightInPixels = m_windowHeight / m_numSpritesY;
                m_tileWidthInPixels = m_tileHeightInPixels / m_spriteAspectRatio;
            }
            else
            {
                m_tileWidthInPixels = m_windowWidth / m_numSpritesX;
                m_tileHeightInPixels = m_tileWidthInPixels * m_spriteAspectRatio;
            }

            m_tileWidthNDC = m_ndcPixelX * m_tileWidthInPixels;
            m_tileHeightNDC = m_ndcPixelY * m_tileHeightInPixels;
        }

        void ScreenPosToNDC(float mouse_x, float mouse_y, float& ndc_x, float& ndc_y)
        {
            ndc_x = (2.0f * mouse_x) / m_windowWidth - 1.0f;
            ndc_y = (2.0f * mouse_y) / m_windowHeight - 1.0f;
        }

        // constructor params
        const char* m_pFilename = NULL;
        float m_numSpritesX = 0.0f;
        float m_numSpritesY = 0.0f;
        float m_windowWidth = 0.0f;
        float m_windowHeight = 0.0f;

        // internal params
        float m_spriteAspectRatio = 0.0f;   // height/width of the sprite in the sprite sheet
        float m_texUSize = 0.0f;  // Sprite size in tex space - U
        float m_texVSize = 0.0f;  // Sprite size in tex space - V
        float m_windowAR = 0.0f;
        float m_ndcPixelX = 0.0f; // Size of pixel in NDC space - X
        float m_ndcPixelY = 0.0f; // Size of pixel in NDC space - y
        float m_tileHeightInPixels = 0.0f;
        float m_tileWidthInPixels = 0.0f;
        float m_tileWidthNDC = 0.0f;
        float m_tileHeightNDC = 0.0f;
        Render::OpenGL::Texture2D m_pSpriteSheet{};
        QuadArray* m_pQuads = NULL;
        Render::OpenGL::ShaderProgram m_spriteTech;

        struct
        {
            GLint BasePos = 0;
            GLint WidthHeight = 0;
            GLint TexCoords = 0;
            GLint TexWidthHeight = 0;
        } m_quadInfoOffsets;

        GLubyte* m_quadInfoBuffer = NULL;
        GLint m_blockSize = 0;
    };

    class OGLDevAppBase final : public SandboxApp
    {
    public:
        OGLDevAppBase() : SandboxApp(1920, 1080) {}

    protected:
        bool onInit() override
        {
            initSpriteBatch();
            createGeometry();
            createShaderProgram();
            createSamplers();

            Render::OpenGL::Commands::Clear(0.3f, 0.3f, 0.3f);

            glDisable(GL_DEPTH_TEST);

            glm::vec3 Pos(0.0f, 5.0f, -22.0f);
            glm::vec3 Target(0.0f, -0.2f, 1.0f);
            glm::vec3 Up(0.0, 1.0f, 0.0f);

            float FOV = 45.0f;
            float zNear = 0.1f;
            float zFar = 100.0f;
            PersProjInfo persProjInfo = { FOV, (float)width(), (float)height(), zNear, zFar };
            projection = Perspective(persProjInfo);

            GLint num;
            glGetIntegerv(GL_MAX_UNIFORM_BLOCK_SIZE, &num);
            printf("%d\n", num);
            glGetIntegerv(GL_MAX_VERTEX_UNIFORM_BLOCKS, &num);
            printf("%d\n", num);
            glGetIntegerv(GL_MAX_VERTEX_UNIFORM_COMPONENTS, &num);
            printf("%d\n", num);
            glGetIntegerv(GL_MAX_UNIFORM_BUFFER_BINDINGS, &num);
            printf("%d\n", num);

            return true;
        }

        void onUpdate(float deltaTime) override
        {
        }

        void onRender() override
        {
            Render::OpenGL::Commands::Viewport(0, 0, width(), height());
            Render::OpenGL::Commands::Clear(Render::ClearFlags::Color | Render::ClearFlags::Depth);

            _spriteSampler.Bind(0);

            std::vector<SpriteBatch::SpriteInfo> Sprites;
            Sprites.resize(5);

            Sprites[0].PixelX = anim_pixelX;
            Sprites[0].PixelY = 0;
            Sprites[0].SpriteRow = anim_row;
            Sprites[0].SpriteCol = 5;
            Sprites[0].SpriteWidth = 1000;

            Sprites[1].PixelX = 500;
            Sprites[1].PixelY = 0;
            Sprites[1].SpriteRow = anim_row;
            Sprites[1].SpriteCol = 5;
            Sprites[1].SpriteWidth = 500;

            Sprites[2].PixelX = 750;
            Sprites[2].PixelY = 0;
            Sprites[2].SpriteRow = anim_row;
            Sprites[2].SpriteCol = 5;
            Sprites[2].SpriteWidth = 250;

            Sprites[3].PixelX = 875;
            Sprites[3].PixelY = 0;
            Sprites[3].SpriteRow = anim_row;
            Sprites[3].SpriteCol = 5;
            Sprites[3].SpriteWidth = 125;

            Sprites[4].PixelX = 875 + 73;
            Sprites[4].PixelY = 0;
            Sprites[4].SpriteRow = anim_row;
            Sprites[4].SpriteCol = 5;
            Sprites[4].SpriteWidth = 73;

            long long CurTime = GetTickCount();

            if ((CurTime - m_prevTime) > 100) {
                anim_row--;

                if (anim_row == 0) {
                    anim_row = 7;
                }

                m_prevTime = CurTime;

                anim_pixelX += 4;

                if (anim_pixelX == 1000) {
                    anim_pixelX = 0;
                }
            }

            _spriteBatch->Render(Sprites);
        }

        void onKeyHandle(int key, int code, int action, int mode) override
        {
            if (action == GLFW_PRESS)
            {
                switch (key)
                {
                case GLFW_KEY_SPACE:
                    break;
                }
            }
        }

        void onMouseHandle(double xPos, double yPos) override
        {
        }

        void onMouseButtonHandle(int button, int action, int mods) override
        {
        }

    private:
        void initSpriteBatch()
        {
            uint32_t NumSpritesX = 6;
            uint32_t NumSpritesY = 8;

            const auto& imgData = _imageLoader.Load("Textures/spritesheet.png");
            _spriteBatch = new SpriteBatch(imgData, NumSpritesX, NumSpritesY, width(), height());
        }

        void createGeometry()
        {
        }

        void createShaderProgram()
        {
        }

        void createSamplers()
        {
            _spriteSampler.Create();
            _spriteSampler.Parameter(Render::TextureParam::MinFilter, Render::TextureFilter::Linear);
            _spriteSampler.Parameter(Render::TextureParam::MagFilter, Render::TextureFilter::Linear);
            _spriteSampler.Parameter(Render::TextureParam::WrapS, Render::TextureWrapping::Repeat);
            _spriteSampler.Parameter(Render::TextureParam::WrapT, Render::TextureWrapping::Repeat);
        }

        Render::OpenGL::Sampler _spriteSampler;

        Assets::ImageLoader _imageLoader{};

        glm::mat4 projection{ 1.0f };
        // цель view-преобразования - переместить все объекты в world вместе с камерой так,
        // чтобы камера находилась в начале координат и смотрела вдоль положительной оси Z.
        // камера также должна быть параллельна земле.
        //glm::mat4 view{ 1.0f };
        Camera3 _camera;
        CameraController _cameraController;
        //FreeLookCameraController _cameraController;

        SpriteBatch* _spriteBatch{ NULL };

        long long m_prevTime = 0;
        int anim_row = 7;
        int anim_col = 0;
        int anim_pixelX = 0;
    };
}
