//------------------------------------------------------------------------------
//  imguirenderer.cc
//  (C) 2012-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "render/stdneb.h"
#include "imguicontext.h"
#include "graphics/graphicsserver.h"
#include "resources/resourceserver.h"
#include "math/rectangle.h"
#include "coregraphics/shaderserver.h"
#include "coregraphics/displaydevice.h"
#include "coregraphics/graphicsdevice.h"
#include "input/inputserver.h"
#include "io/ioserver.h"
#include "frame/framesubgraph.h"
#include "core/cvar.h"
#include "appgame/gameapplication.h"

#include "imgui_internal.h"
#include "frame/default.h"
#include "frame/imguiwindow.h"
#include "coregraphics/swapchain.h"
#include "gpulang/dynui/imgui/shaders/imgui.h"

#include "imguidisplayeventhandler.h"
#include "imguidetach.h"

using namespace Math;
using namespace CoreGraphics;
using namespace Base;
using namespace Input;

namespace Dynui
{
Util::Array<Util::String> ImguiDragAndDropFiles;
const char* EditorUIPath = "user:nebula/editor/editorui.ini";
ImGuiKey NebulaToImguiKeyCodes[] =
{
    ImGuiKey_Backspace,      // Code::Back
    ImGuiKey_Tab,            // Code::Tab
    ImGuiKey_None,           // Code::Clear (No direct mapping)
    ImGuiKey_Enter,          // Code::Return
    ImGuiKey_LeftShift,      // Code::Shift (Assuming Left Shift)
    ImGuiKey_LeftCtrl,       // Code::Control (Assuming Left Control)
    ImGuiKey_Menu,           // Code::Menu
    ImGuiKey_Pause,          // Code::Pause
    ImGuiKey_CapsLock,       // Code::Capital
    ImGuiKey_Escape,         // Code::Escape
    ImGuiKey_None,           // Code::Convert (No direct mapping)
    ImGuiKey_None,           // Code::NonConvert (No direct mapping)
    ImGuiKey_None,           // Code::Accept (No direct mapping)
    ImGuiKey_None,           // Code::ModeChange (No direct mapping)
    ImGuiKey_Space,          // Code::Space
    ImGuiKey_PageUp,         // Code::Prior
    ImGuiKey_PageDown,       // Code::Next
    ImGuiKey_End,            // Code::End
    ImGuiKey_Home,           // Code::Home
    ImGuiKey_LeftArrow,      // Code::Left
    ImGuiKey_RightArrow,     // Code::Right
    ImGuiKey_UpArrow,        // Code::Up
    ImGuiKey_DownArrow,      // Code::Down
    ImGuiKey_None,           // Code::Select (No direct mapping)
    ImGuiKey_PrintScreen,    // Code::Print
    ImGuiKey_None,           // Code::Execute (No direct mapping)
    ImGuiKey_PrintScreen,    // Code::Snapshot
    ImGuiKey_Insert,         // Code::Insert
    ImGuiKey_Delete,         // Code::Delete
    ImGuiKey_None,           // Code::Help (No direct mapping)
    ImGuiKey_LeftSuper,          // Code::LeftWindows (No direct mapping)
    ImGuiKey_RightSuper,          // Code::RightWindows (No direct mapping)
    ImGuiKey_None,           // Code::Apps (No direct mapping)
    ImGuiKey_None,           // Code::Sleep (No direct mapping)
    ImGuiKey_Keypad0,        // Code::NumPad0
    ImGuiKey_Keypad1,        // Code::NumPad1
    ImGuiKey_Keypad2,        // Code::NumPad2
    ImGuiKey_Keypad3,        // Code::NumPad3
    ImGuiKey_Keypad4,        // Code::NumPad4
    ImGuiKey_Keypad5,        // Code::NumPad5
    ImGuiKey_Keypad6,        // Code::NumPad6
    ImGuiKey_Keypad7,        // Code::NumPad7
    ImGuiKey_Keypad8,        // Code::NumPad8
    ImGuiKey_Keypad9,        // Code::NumPad9
    ImGuiKey_KeypadMultiply, // Code::Multiply
    ImGuiKey_KeypadAdd,      // Code::Add
    ImGuiKey_KeypadSubtract, // Code::Subtract
    ImGuiKey_None,           // Code::Separator (No direct mapping)
    ImGuiKey_KeypadDecimal,  // Code::Decimal
    ImGuiKey_KeypadDivide,   // Code::Divide
    ImGuiKey_F1,             // Code::F1
    ImGuiKey_F2,             // Code::F2
    ImGuiKey_F3,             // Code::F3
    ImGuiKey_F4,             // Code::F4
    ImGuiKey_F5,             // Code::F5
    ImGuiKey_F6,             // Code::F6
    ImGuiKey_F7,             // Code::F7
    ImGuiKey_F8,             // Code::F8
    ImGuiKey_F9,             // Code::F9
    ImGuiKey_F10,            // Code::F10
    ImGuiKey_F11,            // Code::F11
    ImGuiKey_F12,            // Code::F12
    ImGuiKey_NumLock,        // Code::NumLock
    ImGuiKey_ScrollLock,     // Code::Scroll
    ImGuiKey_Semicolon,      // Code::Semicolon
    ImGuiKey_Slash,          // Code::Slash
    ImGuiKey_GraveAccent,    // Code::Tilde
    ImGuiKey_LeftBracket,    // Code::LeftBracket
    ImGuiKey_RightBracket,   // Code::RightBracket
    ImGuiKey_Backslash,      // Code::BackSlash
    ImGuiKey_Apostrophe,     // Code::Quote
    ImGuiKey_Comma,          // Code::Comma
    ImGuiKey_None,           // Code::Underbar (No direct mapping)
    ImGuiKey_Period,         // Code::Period
    ImGuiKey_Minus,          // Code::Minus
    ImGuiKey_Equal,          // Code::Equality
    ImGuiKey_LeftShift,      // Code::LeftShift
    ImGuiKey_RightShift,     // Code::RightShift
    ImGuiKey_LeftCtrl,       // Code::LeftControl
    ImGuiKey_RightCtrl,      // Code::RightControl
    ImGuiKey_LeftAlt,        // Code::LeftMenu (assuming this maps to Alt)
    ImGuiKey_RightAlt,       // Code::RightMenu
    ImGuiKey_None,           // Code::BrowserBack (No direct mapping in ImGuiKey)
    ImGuiKey_None,           // Code::BrowserForward (No direct mapping in ImGuiKey)
    ImGuiKey_None,           // Code::BrowserRefresh (No direct mapping in ImGuiKey)
    ImGuiKey_None,           // Code::BrowserStop (No direct mapping in ImGuiKey)
    ImGuiKey_None,           // Code::BrowserSearch (No direct mapping in ImGuiKey)
    ImGuiKey_None,           // Code::BrowserFavorites (No direct mapping in ImGuiKey)
    ImGuiKey_None,           // Code::BrowserHome (No direct mapping in ImGuiKey)
    ImGuiKey_None,           // Code::VolumeMute (No direct mapping in ImGuiKey)
    ImGuiKey_None,           // Code::VolumeDown (No direct mapping in ImGuiKey)
    ImGuiKey_None,           // Code::VolumeUp (No direct mapping in ImGuiKey)
    ImGuiKey_None,           // Code::MediaNextTrack (No direct mapping in ImGuiKey)
    ImGuiKey_None,           // Code::MediaPrevTrack (No direct mapping in ImGuiKey)
    ImGuiKey_None,           // Code::MediaStop (No direct mapping in ImGuiKey)
    ImGuiKey_None,           // Code::MediaPlayPause (No direct mapping in ImGuiKey)
    ImGuiKey_None,           // Code::LaunchMail (No direct mapping in ImGuiKey)
    ImGuiKey_None,           // Code::LaunchMediaSelect (No direct mapping in ImGuiKey)
    ImGuiKey_None,           // Code::LaunchApp1 (No direct mapping in ImGuiKey)
    ImGuiKey_None,           // Code::LaunchApp2 (No direct mapping in ImGuiKey)
    ImGuiKey_0,              // Code::Key0
    ImGuiKey_1,              // Code::Key1
    ImGuiKey_2,              // Code::Key2
    ImGuiKey_3,              // Code::Key3
    ImGuiKey_4,              // Code::Key4
    ImGuiKey_5,              // Code::Key5
    ImGuiKey_6,              // Code::Key6
    ImGuiKey_7,              // Code::Key7
    ImGuiKey_8,              // Code::Key8
    ImGuiKey_9,              // Code::Key9
    ImGuiKey_A,              // Code::A
    ImGuiKey_B,              // Code::B
    ImGuiKey_C,              // Code::C
    ImGuiKey_D,              // Code::D
    ImGuiKey_E,              // Code::E
    ImGuiKey_F,              // Code::F
    ImGuiKey_G,              // Code::G
    ImGuiKey_H,              // Code::H
    ImGuiKey_I,              // Code::I
    ImGuiKey_J,              // Code::J
    ImGuiKey_K,              // Code::K
    ImGuiKey_L,              // Code::L
    ImGuiKey_M,              // Code::M
    ImGuiKey_N,              // Code::N
    ImGuiKey_O,              // Code::O
    ImGuiKey_P,              // Code::P
    ImGuiKey_Q,              // Code::Q
    ImGuiKey_R,              // Code::R
    ImGuiKey_S,              // Code::S
    ImGuiKey_T,              // Code::T
    ImGuiKey_U,              // Code::U
    ImGuiKey_V,              // Code::V
    ImGuiKey_W,              // Code::W
    ImGuiKey_X,              // Code::X
    ImGuiKey_Y,              // Code::Y
    ImGuiKey_Z,              // Code::Z
    ImGuiKey_None,           // Code::NumKeyCodes (No direct mapping, represents total count)
    ImGuiKey_None            // Code::InvalidKey (No direct mapping)
};

// The table is indexed by the key code, so one missing row moves every key after it onto its neighbour
static_assert(sizeof(NebulaToImguiKeyCodes) / sizeof(NebulaToImguiKeyCodes[0]) == Key::InvalidKey + 1, "NebulaToImguiKeyCodes does not match Input::Key::Code");

Ids::IdAllocator<ImguiTextureId> ImguiTextureIdAllocator(0xFFF);

struct ImguiState
{
    CoreGraphics::ShaderId uiShader;
    CoreGraphics::ShaderProgramId prog;
    CoreGraphics::PipelineId pipeline;
    /// the pipeline for the pass a window that was dragged out of the main window draws in
    CoreGraphics::PipelineId windowPipeline = CoreGraphics::InvalidPipelineId;

    Util::FixedArray<CoreGraphics::BufferId> vbos;
    Util::FixedArray<CoreGraphics::BufferId> ibos;
    CoreGraphics::VertexLayoutId vlo;

    IndexT textProjectionConstant;
    IndexT packedTextureInfo;
    IndexT rangeMinConstant;
    IndexT rangeMaxConstant;
    IndexT exposureConstant;
    IndexT colorMaskConstant;
    CoreGraphics::ResourceTableId resourceTable;
    //Ptr<CoreGraphics::BufferLock> vboBufferLock;
    //Ptr<CoreGraphics::BufferLock> iboBufferLock;
    Util::FixedArray<byte*> vertexPtrs;
    Util::FixedArray<byte*> indexPtrs;

    Ptr<ImguiInputHandler> inputHandler;
    Ptr<ImguiDisplayEventHandler> displayEventHandler;
    bool dockOverViewport;

    Util::Array<ImTextureData*> pendingTextureUpdates;

    ImGuiStyle baseStyle;       // unscaled style, the active ImGui style is this scaled by styleScale
    float styleScale = 1.0f;
} state;

IndexT VertexBufferOffset = 0;
IndexT IndexBufferOffset = 0;

IndexT VertexOffset = 0;
IndexT IndexOffset = 0;
IndexT PrimitiveIndexOffset = 0;

SizeT TotalVerticesThisFrame = 0;
SizeT TotalIndicesThisFrame = 0;

static Core::CVar* ui_opacity;

static Core::CVar* ui_game_takes_input;

//------------------------------------------------------------------------------
/**
*/
static inline
bool
GameTakesInput()
{
    return ui_game_takes_input != nullptr && Core::CVarReadInt(ui_game_takes_input) != 0;
}

ImFont* ImguiFont;
ImFont* ImguiBoldFont;
ImFont* ImguiItFont;

//------------------------------------------------------------------------------
/**
    Imgui rendering function
*/
void
ImguiDrawFunction(const CoreGraphics::CmdBufferId cmdBuf, const Math::rectangle<int>& viewport, ImDrawData* data, const CoreGraphics::PipelineId pipeline = CoreGraphics::InvalidPipelineId)
{
    const ImVec2 clipOff = data->DisplayPos;
    const ImVec2 clipScale = data->FramebufferScale;
    const int fbWidth = (int)(data->DisplaySize.x * clipScale.x);
    const int fbHeight = (int)(data->DisplaySize.y * clipScale.y);

    if (data->Textures != nullptr)
    {
        for (ImTextureData* textureData : *data->Textures)
        {
            if (textureData->Status == ImTextureStatus_WantCreate)
            {
                CoreGraphics::TextureCreateInfo texInfo;
                texInfo.name = Util::Format("ImGUI Texture %d", textureData->UniqueID);
                texInfo.width = textureData->Width;
                texInfo.height = textureData->Height;
                texInfo.depth = 1;
                texInfo.mips = 1;
                texInfo.format = textureData->Format == ImTextureFormat_RGBA32 ? CoreGraphics::PixelFormat::R8G8B8A8 : CoreGraphics::PixelFormat::R8;
                texInfo.data = textureData->Pixels;
                texInfo.dataSize = textureData->Width * textureData->Height * textureData->BytesPerPixel;
                texInfo.usage = CoreGraphics::TextureUsage::Sample | CoreGraphics::TextureUsage::TransferDestination;
                CoreGraphics::TextureId tex = CoreGraphics::CreateTexture(texInfo);

                Ids::Id32 id = AllocateImguiTextureId({.nebulaHandle = tex.id});
                textureData->TexID = id;
                textureData->Status = ImTextureStatus_OK;
            }
            else if (textureData->Status == ImTextureStatus_WantDestroy)
            {
                ImguiTextureId& tex = ImguiTextureIdAllocator.Get<0>(textureData->TexID);
                CoreGraphics::DestroyTexture(tex.nebulaHandle);
                tex.nebulaHandle = CoreGraphics::InvalidTextureId;
                ImguiTextureIdAllocator.Dealloc(textureData->TexID);
                textureData->TexID = 0;
                textureData->Status = ImTextureStatus_Destroyed;
            }
            else if (textureData->Status == ImTextureStatus_WantUpdates)
            {
                // Draw can run once per viewport per frame, only queue each texture once
                if (state.pendingTextureUpdates.FindIndex(textureData) == InvalidIndex)
                {
                    state.pendingTextureUpdates.Append(textureData);
                }
            }
        }
    }

    // get renderer
    //const Ptr<BufferLock>& vboLock = renderer->GetVertexBufferLock();
    //const Ptr<BufferLock>& iboLock = renderer->GetIndexBufferLock();
    IndexT currentBuffer = CoreGraphics::GetBufferedFrameIndex();
    BufferId vbo = state.vbos[currentBuffer];
    BufferId ibo = state.ibos[currentBuffer];

    N_CMD_SCOPE(cmdBuf, NEBULA_MARKER_GRAPHICS, "ImGUI");

    // apply shader
    //CoreGraphics::CmdSetShaderProgram(cmdBuf, state.prog);

    // create orthogonal matrix
    mat4 proj = orthooffcenter(data->DisplayPos.x, data->DisplayPos.x + viewport.width(), data->DisplayPos.y + viewport.height(), data->DisplayPos.y, 0.0f, +1.0f);

    TotalVerticesThisFrame += data->TotalVtxCount;
    TotalIndicesThisFrame += data->TotalIdxCount;
    // if buffers are too small, create new buffers
    if (TotalVerticesThisFrame > CoreGraphics::BufferGetSize(state.vbos[currentBuffer]))
    {
        CoreGraphics::BufferUnmap(state.vbos[currentBuffer]);
        CoreGraphics::DestroyBuffer(state.vbos[currentBuffer]);

        CoreGraphics::BufferCreateInfo vboInfo;
        vboInfo.name = "ImGUI VBO"_atm;
        vboInfo.size = Math::roundtopow2(TotalVerticesThisFrame);
        vboInfo.elementSize = CoreGraphics::VertexLayoutGetSize(state.vlo);
        vboInfo.mode = CoreGraphics::HostCached;
        vboInfo.usageFlags = CoreGraphics::BufferUsage::Vertex;
        vboInfo.data = nullptr;
        vboInfo.dataSize = 0;
        state.vbos[currentBuffer] = CoreGraphics::CreateBuffer(vboInfo);
        state.vertexPtrs[currentBuffer] = (byte*)CoreGraphics::BufferMap(state.vbos[currentBuffer]);
    }

    if (TotalIndicesThisFrame > CoreGraphics::BufferGetSize(state.ibos[currentBuffer]))
    {
        CoreGraphics::BufferUnmap(state.ibos[currentBuffer]);
        CoreGraphics::DestroyBuffer(state.ibos[currentBuffer]);

        CoreGraphics::BufferCreateInfo iboInfo;
        iboInfo.name = "ImGUI IBO"_atm;
        iboInfo.size = Math::roundtopow2(TotalIndicesThisFrame);
        iboInfo.elementSize = CoreGraphics::IndexType::SizeOf(IndexType::Index16);
        iboInfo.mode = CoreGraphics::HostCached;
        iboInfo.usageFlags = CoreGraphics::BufferUsage::Index;
        iboInfo.data = nullptr;
        iboInfo.dataSize = 0;
        state.ibos[currentBuffer] = CoreGraphics::CreateBuffer(iboInfo);
        state.indexPtrs[currentBuffer] = (byte*)CoreGraphics::BufferMap(state.ibos[currentBuffer]);
    }

    // setup device
    CoreGraphics::CmdSetGraphicsPipeline(cmdBuf, pipeline != CoreGraphics::InvalidPipelineId ? pipeline : state.pipeline);

    // setup input buffers
    CoreGraphics::CmdSetVertexLayout(cmdBuf, state.vlo);
    CoreGraphics::CmdSetResourceTable(cmdBuf, state.resourceTable, NEBULA_BATCH_GROUP, GraphicsPipeline, nullptr);
    CoreGraphics::CmdSetVertexBuffer(cmdBuf, 0, state.vbos[currentBuffer], 0);
    CoreGraphics::CmdSetIndexBuffer(cmdBuf, IndexType::Index16, state.ibos[currentBuffer], 0);
    CoreGraphics::CmdSetPrimitiveTopology(cmdBuf, CoreGraphics::PrimitiveTopology::TriangleList);
    CoreGraphics::CmdSetViewport(cmdBuf, viewport, 0);
    CoreGraphics::CmdSetScissorRect(cmdBuf, viewport, 0);

    // set projection
    CoreGraphics::CmdPushConstants(cmdBuf, CoreGraphics::GraphicsPipeline, state.textProjectionConstant, sizeof(proj), (byte*)&proj);

    struct TextureInfo
    {
        uint type : 4;
        uint layer : 8;
        uint mip : 4;
        uint useRange : 1;
        uint useAlpha : 1;
        uint splat : 1;
        uint id : 11;
        uint pointFilter : 1;
        uint tonemap : 1;
    };

    union ColorMask
    {
        struct
        {
            uint red: 1;
            uint green: 1;
            uint blue: 1;
            uint alpha: 1;
        };
        uint bits = 0xF;
    };

    IndexT i;
    for (i = 0; i < data->CmdListsCount; i++)
    {
        // get buffer data and calculate size of data to copy
        const ImDrawList* commandList = data->CmdLists[i];
        const unsigned char* vertexBuffer = (unsigned char*)&commandList->VtxBuffer.front();
        const unsigned char* indexBuffer = (unsigned char*)&commandList->IdxBuffer.front();
        const SizeT vertexBufferSize = commandList->VtxBuffer.size() * sizeof(ImDrawVert);                  // 2 for position, 2 for uvs, 1 int for color
        const SizeT indexBufferSize = commandList->IdxBuffer.size() * sizeof(ImDrawIdx);                    // using 16 bit indices

        // if we render too many vertices, we will simply assert, but should never happen really
        n_assert(VertexBufferOffset + (IndexT)commandList->VtxBuffer.size() < CoreGraphics::BufferGetByteSize(state.vbos[currentBuffer]));
        n_assert(IndexBufferOffset + (IndexT)commandList->IdxBuffer.size() < CoreGraphics::BufferGetByteSize(state.ibos[currentBuffer]));

        Memory::Copy(vertexBuffer, state.vertexPtrs[currentBuffer] + VertexBufferOffset, vertexBufferSize);
        Memory::Copy(indexBuffer, state.indexPtrs[currentBuffer] + IndexBufferOffset, indexBufferSize);
        IndexT j;
        for (j = 0; j < commandList->CmdBuffer.size(); j++)
        {
            const ImDrawCmd* command = &commandList->CmdBuffer[j];
            if (command->UserCallback)
            {
                command->UserCallback(commandList, command);
            }
            else
            {
                // ClipRect is in DisplayPos (OS) space; scissors are framebuffer-local
                const float x = (command->ClipRect.x - clipOff.x) * clipScale.x;
                const float y = (command->ClipRect.y - clipOff.y) * clipScale.y;
                const float z = (command->ClipRect.z - clipOff.x) * clipScale.x;
                const float w = (command->ClipRect.w - clipOff.y) * clipScale.y;
                Math::rectangle<int> scissorRect((int)x, (int)y, (int)z, (int)w);
                scissorRect.left = Math::max(0, scissorRect.left);
                scissorRect.top = Math::max(0, scissorRect.top);
                scissorRect.right = Math::min(fbWidth, scissorRect.right);
                scissorRect.bottom = Math::min(fbHeight, scissorRect.bottom);
                if (scissorRect.width() <= 0 || scissorRect.height() <= 0)
                    continue;
                CoreGraphics::CmdSetScissorRect(cmdBuf, scissorRect, 0);

                const ImguiTextureId& tex = ImguiTextureIdAllocator.Get<0>(command->TexRef.GetTexID());
                TextureInfo texInfo;
                texInfo.type = 0;
                texInfo.useRange = tex.useRange;
                texInfo.useAlpha = tex.useAlpha;
                texInfo.splat = tex.splat;
                texInfo.pointFilter = tex.pointFilter;

                // set texture in shader, we shouldn't have to put it into ImGui
                CoreGraphics::TextureIdLock _0(tex.nebulaHandle);
                CoreGraphics::TextureDimensions dims = CoreGraphics::TextureGetDimensions(tex.nebulaHandle);
                Util::StringAtom name = CoreGraphics::TextureGetName(tex.nebulaHandle);
                CoreGraphics::PixelFormat::Code format = CoreGraphics::TextureGetPixelFormat(tex.nebulaHandle);
                texInfo.splat |= CoreGraphics::PixelFormat::ToChannels(format) == 1 ? 1 : 0;
                texInfo.tonemap = tex.tonemap && CoreGraphics::PixelFormat::IsHighDynamicRange(format);
                auto usage = CoreGraphics::TextureGetUsage(tex.nebulaHandle);
                if (HasFlags(usage, CoreGraphics::TextureUsage::Render) || HasFlags(usage, CoreGraphics::TextureUsage::ReadWrite))
                {
                    texInfo.useAlpha = false;
                }
                SizeT layers = CoreGraphics::TextureGetNumLayers(tex.nebulaHandle);
                if (layers > 1)
                {
                    texInfo.type = 1;
                }
                if (dims.depth > 1)
                {
                    texInfo.type = 2;
                }
                // cubes are bound as cubes, the layer picks the face
                if (CoreGraphics::TextureGetType(tex.nebulaHandle) == CoreGraphics::TextureCube)
                {
                    texInfo.type = 3;
                }
                texInfo.layer = tex.layer;
                texInfo.mip = tex.mip;
                texInfo.id = CoreGraphics::TextureGetBindlessHandle(tex.nebulaHandle);

                ColorMask colorMask;
                colorMask.red = tex.red;
                colorMask.green = tex.green;
                colorMask.blue = tex.blue;
                colorMask.alpha = tex.alpha;

                CoreGraphics::CmdPushConstants(cmdBuf, CoreGraphics::GraphicsPipeline, state.packedTextureInfo, sizeof(TextureInfo), (byte*)& texInfo);
                CoreGraphics::CmdPushConstants(cmdBuf, CoreGraphics::GraphicsPipeline, state.colorMaskConstant, sizeof(ColorMask), (byte*)&colorMask);
                if (texInfo.useRange)
                {
                    CoreGraphics::CmdPushConstants(cmdBuf, CoreGraphics::GraphicsPipeline, state.rangeMinConstant, sizeof(float), &tex.rangeMin);
                    CoreGraphics::CmdPushConstants(cmdBuf, CoreGraphics::GraphicsPipeline, state.rangeMaxConstant, sizeof(float), &tex.rangeMax);
                }
                if (texInfo.tonemap)
                {
                    CoreGraphics::CmdPushConstants(cmdBuf, CoreGraphics::GraphicsPipeline, state.exposureConstant, sizeof(float), &tex.exposure);
                }

                // setup primitive. The indices are 16 bit, a draw list with more vertices than they reach is split
                // into chunks, the vertex offset of the command is where its chunk starts
                CoreGraphics::PrimitiveGroup primitive;
                primitive.SetNumIndices(command->ElemCount);
                primitive.SetBaseIndex(IndexOffset + command->IdxOffset);
                primitive.SetBaseVertex(VertexOffset + command->VtxOffset);

                // prepare render device and draw
                CoreGraphics::CmdDraw(cmdBuf, primitive);
            }
        }

        // bump vertices
        VertexOffset += commandList->VtxBuffer.size();
        IndexOffset += commandList->IdxBuffer.size();

        // lock buffers
        VertexBufferOffset += vertexBufferSize;
        IndexBufferOffset += indexBufferSize;
    }

}

//------------------------------------------------------------------------------
/**
    @todo   update imgui and uncomment the commented code below!
*/
void
ImguiContext::RecoverImGuiContextErrors()
{
    ImGuiContext& g = *ImGui::GetCurrentContext();

    while (g.CurrentWindowStack.Size > 0)
    {
#ifdef IMGUI_HAS_TABLE
        while (g.CurrentTable && (g.CurrentTable->OuterWindow == g.CurrentWindow || g.CurrentTable->InnerWindow == g.CurrentWindow))
        {
            n_warning("Recovered from missing EndTable() call.");
            ImGui::EndTable();
        }
#endif

        while (g.CurrentTabBar != NULL)
        {
            n_warning("WARNING: Recovered from missing ImGui::EndTabBar() call.\n");
            ImGui::EndTabBar();
        }

        while (g.CurrentWindow->DC.TreeDepth > 0)
        {
            n_warning("WARNING: Recovered from missing ImGui::TreePop() call.\n");
            ImGui::TreePop();
        }

        //while (g.GroupStack.Size > g.CurrentWindow->DC.StackSizesOnBegin.SizeOfGroupStack)
        //{
        //  n_warning("WARNING: Recovered from missing ImGui::EndGroup() call.\n");
        //  ImGui::EndGroup();
        //}

        while (g.CurrentWindow->IDStack.Size > 1)
        {
            n_warning("WARNING: Recovered from missing ImGui::PopID() call.\n");
            ImGui::PopID();
        }

        //while (g.ColorStack.Size > g.CurrentWindow->DC.StackSizesOnBegin.SizeOfColorStack)
        //{
        //  n_warning("WARNING: Recovered from missing PopStyleColor() for '%s'\n", ImGui::GetStyleColorName(g.ColorStack.back().Col));
        //  ImGui::PopStyleColor();
        //}
        //while (g.StyleVarStack.Size > g.CurrentWindow->DC.StackSizesOnBegin.SizeOfStyleVarStack)
        //{
        //  n_warning("WARNING: Recovered from missing ImGui::PopStyleVar() call.\n");
        //  ImGui::PopStyleVar();
        //}
        //while (g.FocusScopeStack.Size > g.CurrentWindow->DC.StackSizesOnBegin.SizeOfFocusScopeStack)
        //{
        //  n_warning("WARNING: Recovered from missing ImGui::PopFocusScope() call.\n");
        //  ImGui::PopFocusScope();
        //}

        if (g.CurrentWindowStack.Size == 1)
        {
            break;
        }

        if (g.CurrentWindow->Flags & ImGuiWindowFlags_ChildWindow)
        {
            n_warning("WARNING: Recovered from missing ImGui::EndChild() call.\n");
            ImGui::EndChild();
        }
        else
        {
            n_warning("WARNING: Recovered from missing ImGui::End() call.\n");
            ImGui::End();
        }
    }
}

__ImplementPluginContext(ImguiContext);

// The keys a text field did not take
Util::Delegate<bool(Input::Key::Code, bool, Input::Modifier::Code)> ImguiContext::keyCallback;

//------------------------------------------------------------------------------
/**
    Draws the UI of a window ImGui made for a window dragged out of the main window, and shows it in
    the window. The main window is presented by whoever draws the scene, this is for the others only
*/
void
ImguiContext::PresentWindow(const CoreGraphics::WindowId window, IndexT frameIndex, IndexT bufferIndex)
{
    n_assert(CoreGraphics::WindowGetUserData(window) != nullptr);
    const CoreGraphics::DisplayMode mode = CoreGraphics::WindowGetDisplayMode(window);
    const CoreGraphics::SwapchainId swapchain = CoreGraphics::WindowGetSwapchain(window);

    const CoreGraphics::WindowId previous = CoreGraphics::UpdatingWindow;
    CoreGraphics::UpdatingWindow = window;
    FrameScript_imguiwindow::Bind_Scene(FrameScript_default::Submission_Scene);
    FrameScript_imguiwindow::Run(Math::rectangle<int>(0, 0, mode.GetWidth(), mode.GetHeight()), frameIndex, bufferIndex);
    CoreGraphics::UpdatingWindow = previous;

    CoreGraphics::SwapchainSwap(swapchain);
    const CoreGraphics::QueueType queue = CoreGraphics::SwapchainGetQueueType(swapchain);

    CoreGraphics::CmdBufferId cmdBuf = CoreGraphics::SwapchainAllocateCmds(swapchain);
    CoreGraphics::CmdBufferBeginInfo beginInfo;
    beginInfo.submitDuringPass = false;
    beginInfo.resubmittable = false;
    beginInfo.submitOnce = true;
    CoreGraphics::CmdBeginRecord(cmdBuf, beginInfo);
    CoreGraphics::CmdBeginMarker(cmdBuf, NEBULA_MARKER_TURQOISE, "Swap Window");

    FrameScript_imguiwindow::Synchronize("Present_Sync", cmdBuf, CoreGraphics::GraphicsQueueType, { { FrameScript_imguiwindow::TextureIndex::WindowBuffer, CoreGraphics::PipelineStage::TransferRead } }, nullptr);
    CoreGraphics::SwapchainCopy(swapchain, cmdBuf, FrameScript_imguiwindow::Export_WindowBuffer.tex);

    CoreGraphics::CmdEndMarker(cmdBuf);
    CoreGraphics::CmdFinishQueries(cmdBuf);
    CoreGraphics::CmdEndRecord(cmdBuf);
    CoreGraphics::SubmitCommandBuffers(
        { cmdBuf }
        , queue
        , { FrameScript_imguiwindow::Submission_WindowUI }
#if NEBULA_GRAPHICS_DEBUG
        , "Swap Window"
#endif
    );
    CoreGraphics::DeferredDestroyCmdBuffer(cmdBuf);
}

//------------------------------------------------------------------------------
/**
    Tell ImGui where the monitors are. It keeps popups and windows of their own inside of them, so
    they are in the coordinates its windows are placed in
*/
static void
UpdateImguiMonitors(const Util::FixedArray<CoreGraphics::Monitor>& monitors, float dpiScale)
{
    // ImGui can't do without one. While all of them are gone, which happens when they are switched
    // off, the last ones are kept
    if (monitors.Size() == 0)
    {
        return;
    }

    ImGuiPlatformIO& platform_io = ImGui::GetPlatformIO();
    platform_io.Monitors.resize(0);
    for (const auto& monitor : monitors)
    {
        ImGuiPlatformMonitor imguiMonitor;
        imguiMonitor.DpiScale = dpiScale;
        imguiMonitor.MainPos = ImVec2((float)monitor.workX, (float)monitor.workY);
        imguiMonitor.MainSize = ImVec2((float)monitor.workWidth, (float)monitor.workHeight);
        imguiMonitor.WorkPos = imguiMonitor.MainPos;
        imguiMonitor.WorkSize = imguiMonitor.MainSize;
        platform_io.Monitors.push_back(imguiMonitor);
    }
}

//------------------------------------------------------------------------------
/**
    A window that got its OS window when it was let go takes the keyboard with it. ImGui makes the
    window without taking the focus, so without this the keys keep going to the main window although
    the dropped window is the one ImGui has focused
*/
static void
FocusDetachedWindow()
{
    if (ImguiDetach::State.focusOnShow == 0)
    {
        return;
    }

    ImGuiWindow* window = ImGui::FindWindowByID(ImguiDetach::State.focusOnShow);
    if (window == nullptr)
    {
        ImguiDetach::State.focusOnShow = 0;
        return;
    }

    // The OS window is made at the end of the frame the window was let go on, and is shown then
    ImGuiViewport* viewport = window->Viewport;
    if (!window->ViewportOwned || viewport == nullptr || !viewport->PlatformWindowCreated || viewport->PlatformHandle == nullptr)
    {
        return;
    }

    ImguiDetach::State.focusOnShow = 0;
    ImGui::GetPlatformIO().Platform_SetWindowFocus(viewport);
    ImGui::FocusWindow(window);
}

//------------------------------------------------------------------------------
/**
*/
void
ImguiContext::SetKeyCallback(Util::Delegate<bool(Input::Key::Code, bool, Input::Modifier::Code)> callback)
{
    keyCallback = callback;
}

//------------------------------------------------------------------------------
/**
*/
ImguiContext::ImguiContext()
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
ImguiContext::~ImguiContext()
{

}

struct ImGuiSecondaryWindowData
{
    CoreGraphics::CmdBufferId buf;
    Math::rectangle<int> viewport;
    ImGuiID id;
};



//------------------------------------------------------------------------------
/**
*/
void
ImguiContext::Create()
{
    ui_opacity = Core::CVarCreate(Core::CVar_Float, "ui_opacity", "1.0", "Global UI opacity (0..1)");
    ui_game_takes_input = Core::CVarCreate(Core::CVar_Int, "ui_game_takes_input", "0",
        "Non-zero while the game owns the input: the ui keeps receiving the events but stops taking mouse buttons, the wheel and key downs");

    __bundle.OnViewportResized = ImguiContext::OnViewportResized;
    Graphics::GraphicsServer::Instance()->RegisterGraphicsContext(&__bundle, &__state);

    state.dockOverViewport = false;

    // allocate imgui shader
    state.uiShader = CoreGraphics::ShaderGet("shd:imgui/shaders/imgui.gplb");
    state.prog = CoreGraphics::ShaderGetProgram(state.uiShader, CoreGraphics::ShaderFeatureMask("Static"));

    state.resourceTable = CoreGraphics::ShaderCreateResourceTable(state.uiShader, NEBULA_BATCH_GROUP);

    state.textProjectionConstant = offsetof(Imgui::ImGuiData, TextProjectionModel);
    state.packedTextureInfo = offsetof(Imgui::ImGuiData, PackedTextureInfo);
    state.rangeMinConstant = offsetof(Imgui::ImGuiData, RangeMin);
    state.rangeMaxConstant = offsetof(Imgui::ImGuiData, RangeMax);
    state.exposureConstant = offsetof(Imgui::ImGuiData, Exposure);
    state.colorMaskConstant = offsetof(Imgui::ImGuiData, ColorMask);

    state.inputHandler = ImguiInputHandler::Create();
    Input::InputServer::Instance()->AttachInputHandler(Input::InputPriority::DynUi, state.inputHandler.upcast<Input::InputHandler>());
    state.displayEventHandler = ImguiDisplayEventHandler::Create();
    CoreGraphics::DisplayDevice::Instance()->AttachEventHandler(state.displayEventHandler.upcast<CoreGraphics::DisplayEventHandler>());

    // create vertex buffer
    Util::Array<CoreGraphics::VertexComponent> components;
    components.Append(VertexComponent(0, VertexComponent::Float2, 0));
    components.Append(VertexComponent(1, VertexComponent::Float2, 0));
    components.Append(VertexComponent(2, VertexComponent::UByte4N, 0));
    state.vlo = CoreGraphics::CreateVertexLayout({ .name = "ImGui"_atm, .comps = components });

    // The window's script draws the UI. The editor's panels draw into the same
    // draw data, so this is where the editor shows up
    FrameScript_default::RegisterSubgraph_ImGuiUpdateTextures_Compute([](const CoreGraphics::CmdBufferId cmdBuf, const CoreGraphics::QueueType queue, const Math::rectangle<int>& viewport, const IndexT, const IndexT)
        {
            for (ImTextureData* textureData : state.pendingTextureUpdates)
            {
                CoreGraphics::BufferCreateInfo updateBuf;
                updateBuf.byteSize = textureData->Width * textureData->Height * textureData->BytesPerPixel;
                updateBuf.dataSize = textureData->Width * textureData->Height * textureData->BytesPerPixel;
                updateBuf.data = textureData->Pixels;
                updateBuf.usageFlags = CoreGraphics::BufferUsage::TransferSource;
                // Host memory gets the pixels written when it's created. A device local buffer would get
                // them from a separate upload copy, which the copy below doesn't wait for
                updateBuf.mode = CoreGraphics::HostLocal;
                CoreGraphics::BufferId buf = CoreGraphics::CreateBuffer(updateBuf);

                const ImguiTextureId& tex = ImguiTextureIdAllocator.Get<0>(textureData->GetTexID());

                Util::Array<CoreGraphics::BufferCopy, 4> sourceCopies;
                Util::Array<CoreGraphics::TextureCopy, 4> destinationCopies;
                for (const ImTextureRect& rect : textureData->Updates)
                {
                    // The staging buffer holds the whole texture, so point each copy at its rect
                    CoreGraphics::BufferCopy& bufCpy = sourceCopies.Emplace();
                    bufCpy.imageHeight = 0;
                    bufCpy.rowLength = textureData->Width;
                    bufCpy.offset = (rect.y * textureData->Width + rect.x) * textureData->BytesPerPixel;
                    CoreGraphics::TextureCopy& texCpy = destinationCopies.Emplace();
                    texCpy.mip = 0;
                    texCpy.bits = CoreGraphics::ImageBits::ColorBits;
                    texCpy.layer = 0;
                    texCpy.region = Math::rectangle<int>(rect.x, rect.y, rect.x + rect.w, rect.y + rect.h);
                }
                if (sourceCopies.IsEmpty())
                {
                    CoreGraphics::DestroyBuffer(buf);
                    textureData->Status = ImTextureStatus_OK;
                    continue;
                }

                // The texture is sampled by the ImGui pass, so move it to transfer layout for the copy and back after
                const CoreGraphics::TextureSubresourceInfo subres = CoreGraphics::TextureSubresourceInfo::Color();
                CoreGraphics::CmdBarrier(
                    cmdBuf
                    , CoreGraphics::PipelineStage::AllShadersRead
                    , CoreGraphics::PipelineStage::TransferWrite
                    , CoreGraphics::BarrierDomain::Global
                    , { CoreGraphics::TextureBarrierInfo{ .tex = tex.nebulaHandle, .subres = subres } }
                );
                CoreGraphics::CmdCopy(cmdBuf, buf, sourceCopies, tex.nebulaHandle, destinationCopies);
                CoreGraphics::CmdBarrier(
                    cmdBuf
                    , CoreGraphics::PipelineStage::TransferWrite
                    , CoreGraphics::PipelineStage::AllShadersRead
                    , CoreGraphics::BarrierDomain::Global
                    , { CoreGraphics::TextureBarrierInfo{ .tex = tex.nebulaHandle, .subres = subres } }
                );
                CoreGraphics::DestroyBuffer(buf);
                textureData->Status = ImTextureStatus_OK;
            }
            state.pendingTextureUpdates.Clear();
        });
    FrameScript_default::RegisterSubgraphPipelines_ImGUI_Render([](const CoreGraphics::RenderPassId pass)
        {
            CoreGraphics::InputAssemblyKey inputAssembly{ CoreGraphics::PrimitiveTopology::TriangleList, false };
            if (state.pipeline != CoreGraphics::InvalidPipelineId)
                CoreGraphics::DestroyGraphicsPipeline(state.pipeline);
            state.pipeline = CoreGraphics::CreateGraphicsPipeline({ state.prog, CoreGraphics::InvalidPassId, 0, pass, inputAssembly });
        });
    FrameScript_default::RegisterSubgraph_ImGUI_Render([](const CoreGraphics::CmdBufferId cmdBuf, const CoreGraphics::QueueType queue, const Math::rectangle<int>& viewport, const IndexT frame, const IndexT bufferIndex)
        {
#ifdef NEBULA_NO_DYNUI_ASSERTS
            ImguiContext::RecoverImGuiContextErrors();
#endif
            N_MARKER_BEGIN(ImGuiRender, ImGUI)
            ImGui::Render();
            ImGui::UpdatePlatformWindows();
            N_MARKER_END()
            if (CoreGraphics::UpdatingWindow != CoreGraphics::InvalidWindowId)
            {
                void* userData = CoreGraphics::WindowGetUserData(CoreGraphics::UpdatingWindow);
                if (userData == nullptr)
                {
                    N_SCOPE(Draw, ImGUI)
                    ImguiDrawFunction(cmdBuf, viewport, ImGui::GetDrawData());
                }
                else
                {
                    N_MARKER_BEGIN(ImGuiSecondaryWindowRender, ImGUI)
                    ImGuiPlatformIO& platform_io = ImGui::GetPlatformIO();
                    ImGuiSecondaryWindowData data;
                    for (int i = 1; i < platform_io.Viewports.Size; i++)
                    {
                        ImGuiViewport* imguiViewport = platform_io.Viewports[i];
                        if (imguiViewport->ID == *static_cast<ImGuiID*>(userData))
                            ImguiDrawFunction(cmdBuf, viewport, imguiViewport->DrawData);
                    }
                    N_MARKER_END()
                }
            }
            else
            {
                N_SCOPE(Draw, ImGUI)
                ImguiDrawFunction(cmdBuf, viewport, ImGui::GetDrawData());
            }
            IndexT currentBuffer = CoreGraphics::GetBufferedFrameIndex();
            CoreGraphics::BufferFlush(state.vbos[currentBuffer]);
            CoreGraphics::BufferFlush(state.ibos[currentBuffer]);
        });

    SizeT numBuffers = CoreGraphics::GetNumBufferedFrames();

    CoreGraphics::BufferCreateInfo vboInfo;
    vboInfo.name = "ImGUI VBO"_atm;
    vboInfo.size = 1;
    vboInfo.elementSize = CoreGraphics::VertexLayoutGetSize(state.vlo);
    vboInfo.mode = CoreGraphics::HostCached;
    vboInfo.usageFlags = CoreGraphics::BufferUsage::Vertex;
    vboInfo.data = nullptr;
    vboInfo.dataSize = 0;
    state.vbos.Resize(numBuffers);
    IndexT i;
    for (i = 0; i < numBuffers; i++)
    {
        state.vbos[i] = CoreGraphics::CreateBuffer(vboInfo);
    }

    CoreGraphics::BufferCreateInfo iboInfo;
    iboInfo.name = "ImGUI IBO"_atm;
    iboInfo.size = 1;
    iboInfo.elementSize = CoreGraphics::IndexType::SizeOf(IndexType::Index16);
    iboInfo.mode = CoreGraphics::HostCached;
    iboInfo.usageFlags = CoreGraphics::BufferUsage::Index;
    iboInfo.data = nullptr;
    iboInfo.dataSize = 0;
    state.ibos.Resize(numBuffers);
    for (i = 0; i < numBuffers; i++)
    {
        iboInfo.name = Util::String::Sprintf("imgui_ibo_%d", i);
        state.ibos[i] = CoreGraphics::CreateBuffer(iboInfo);
    }

    // map buffer
    state.vertexPtrs.Resize(numBuffers);
    state.indexPtrs.Resize(numBuffers);
    for (i = 0; i < numBuffers; i++)
    {
        state.vertexPtrs[i] = (byte*)CoreGraphics::BufferMap(state.vbos[i]);
        state.indexPtrs[i] = (byte*)CoreGraphics::BufferMap(state.ibos[i]);
    }

    // get display mode, this will be our default size. A run with no window has no window to ask,
    // and these numbers are only ever used as metrics by ImGui then, so the plain default stands
    DisplayMode mode =
        (MainWindow != InvalidWindowId) ? WindowGetDisplayMode(MainWindow) : DisplayMode(0, 0, 1280, 1024);

    float scaleFactor = mode.GetContentScale();
    // setup Imgui
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)mode.GetWidth(), (float)mode.GetHeight());
    io.DeltaTime = 1 / 60.0f;
    //io.PixelCenterOffset = 0.0f;
    //io.FontTexUvForWhite = ImVec2(1, 1);
    //io.RenderDrawListsFn = ImguiDrawFunction;

    ImGuiStyle& style = ImGui::GetStyle();

    // everything above is defined unscaled, keep it as the base style and apply the content scale on top
    state.baseStyle = style;
    state.styleScale = scaleFactor;
    ImguiContext::ApplyBaseStyle();

    // enable keyboard navigation
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
#ifdef IMGUI_HAS_DOCK
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
#endif

    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    // large windows, like the profiler with many threads, have more vertices than 16 bit indices reach
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;

#ifdef IMGUI_HAS_VIEWPORT
    io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;
    io.BackendFlags |= ImGuiBackendFlags_PlatformHasViewports;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasViewports;
    io.BackendFlags |= ImGuiBackendFlags_HasMouseHoveredViewport;
    io.BackendFlags |= ImGuiBackendFlags_HasParentViewport;


    ImGuiPlatformIO& platform_io = ImGui::GetPlatformIO();
    platform_io.Platform_CreateWindow = [](ImGuiViewport* vp)
    {
        CoreGraphics::WindowCreateInfo windowInfo;
        windowInfo.mode = CoreGraphics::DisplayMode(vp->Pos.x, vp->Pos.y, vp->Size.x, vp->Size.y);
        windowInfo.mode.SetContentScale(vp->DpiScale);
        windowInfo.title = "ImGUI Window";
        windowInfo.fullscreen = false;
        windowInfo.resizable = true;
        windowInfo.vsync = false;
        windowInfo.decorated = false;
        windowInfo.userData = &vp->ID;
        CoreGraphics::WindowId wnd = CoreGraphics::CreateWindow(windowInfo);
        Graphics::GraphicsServer::Instance()->AddWindow(wnd);
        ImGuiWindowHandle* wndHandle = new ImGuiWindowHandle;
        wndHandle->wnd = wnd;
        vp->PlatformHandle = reinterpret_cast<void*>(wndHandle);
    };
    platform_io.Platform_DestroyWindow = [](ImGuiViewport* vp)
    {
        ImGuiWindowHandle* wndHandle = static_cast<ImGuiWindowHandle*>(vp->PlatformHandle);
        Graphics::GraphicsServer::Instance()->RemoveWindow(wndHandle->wnd);
        CoreGraphics::DestroyWindow(wndHandle->wnd);
        delete wndHandle;
        vp->PlatformHandle = nullptr;
    };
    platform_io.Platform_GetWindowPos = [](ImGuiViewport* vp) -> ImVec2
    {
        ImGuiWindowHandle* wndHandle = static_cast<ImGuiWindowHandle*>(vp->PlatformHandle);
        Math::int2 pos = CoreGraphics::WindowGetPosition(wndHandle->wnd);
        return ImVec2(pos.x, pos.y);
    };
    platform_io.Platform_SetWindowPos = [](ImGuiViewport* vp, ImVec2 pos)
    {
        ImGuiWindowHandle* wndHandle = static_cast<ImGuiWindowHandle*>(vp->PlatformHandle);
        wndHandle->ownPosFrame = ImGui::GetFrameCount();
        CoreGraphics::WindowReposition(wndHandle->wnd, pos.x, pos.y);
    };
    platform_io.Platform_GetWindowSize = [](ImGuiViewport* vp) -> ImVec2
    {
        ImGuiWindowHandle* wndHandle = static_cast<ImGuiWindowHandle*>(vp->PlatformHandle);
        Math::int2 size = CoreGraphics::WindowGetSize(wndHandle->wnd);
        return ImVec2(size.x, size.y);
    };
    platform_io.Platform_SetWindowSize = [](ImGuiViewport* vp, ImVec2 size)
    {
        ImGuiWindowHandle* wndHandle = static_cast<ImGuiWindowHandle*>(vp->PlatformHandle);
        wndHandle->ownSizeFrame = ImGui::GetFrameCount();
        CoreGraphics::WindowResize(wndHandle->wnd, size.x, size.y);
    };
    platform_io.Platform_SetWindowTitle = [](ImGuiViewport* vp, const char* str)
    {
        ImGuiWindowHandle* wndHandle = static_cast<ImGuiWindowHandle*>(vp->PlatformHandle);
        CoreGraphics::WindowSetTitle(wndHandle->wnd, Util::String(str));
    };
    platform_io.Platform_ShowWindow = [](ImGuiViewport* vp)
    {
        ImGuiWindowHandle* wndHandle = static_cast<ImGuiWindowHandle*>(vp->PlatformHandle);
        CoreGraphics::WindowShow(wndHandle->wnd);
    };
    platform_io.Platform_SetWindowFocus = [](ImGuiViewport* vp)
    {
        ImGuiWindowHandle* wndHandle = static_cast<ImGuiWindowHandle*>(vp->PlatformHandle);
        CoreGraphics::WindowTakeFocus(wndHandle->wnd);
    };
    platform_io.Platform_GetWindowFocus = [](ImGuiViewport* vp) -> bool
    {
        ImGuiWindowHandle* wndHandle = static_cast<ImGuiWindowHandle*>(vp->PlatformHandle);
        return CoreGraphics::FocusWindow == wndHandle->wnd;
    };
    platform_io.Renderer_RenderWindow = [](ImGuiViewport* vp, void* render_arg)
    {
        ImGuiSecondaryWindowData* data = static_cast<ImGuiSecondaryWindowData*>(render_arg);
        ImguiDrawFunction(data->buf, data->viewport, vp->DrawData);
    };
    platform_io.Platform_UpdateWindow = [](ImGuiViewport* vp) -> void
    {
        ImGuiWindowHandle* wndHandle = static_cast<ImGuiWindowHandle*>(vp->PlatformHandle);
        const bool noInputs = (vp->Flags & ImGuiViewportFlags_NoInputs) != 0;
        CoreGraphics::WindowSetMousePassThrough(wndHandle->wnd, noInputs);
    };

    

    const auto& monitors = CoreGraphics::DisplayDevice::Instance()->GetMonitors();
    UpdateImguiMonitors(monitors, mode.GetContentScale());

    // A window dragged out of the main window draws its UI in its own script. The main window's
    // script draws the scene with the UI over it, and copied to the other windows it shows the main
    // window in each of them. The script is as big as the largest monitor, so a window fits on any
    FrameScript_imguiwindow::RegisterSubgraphPipelines_ImGUI_Render([](const CoreGraphics::RenderPassId pass)
        {
            CoreGraphics::InputAssemblyKey inputAssembly{ CoreGraphics::PrimitiveTopology::TriangleList, false };
            if (state.windowPipeline != CoreGraphics::InvalidPipelineId)
            {
                CoreGraphics::DestroyGraphicsPipeline(state.windowPipeline);
            }
            state.windowPipeline = CoreGraphics::CreateGraphicsPipeline({ state.prog, CoreGraphics::InvalidPassId, 0, pass, inputAssembly });
        });
    FrameScript_imguiwindow::RegisterSubgraph_ImGUI_Render([](const CoreGraphics::CmdBufferId cmdBuf, const CoreGraphics::QueueType queue, const Math::rectangle<int>& viewport, const IndexT frame, const IndexT bufferIndex)
        {
            if (CoreGraphics::UpdatingWindow == CoreGraphics::InvalidWindowId)
            {
                return;
            }
            void* userData = CoreGraphics::WindowGetUserData(CoreGraphics::UpdatingWindow);
            if (userData == nullptr)
            {
                return;
            }

            N_SCOPE(DrawWindow, ImGUI)
            ImGuiPlatformIO& platformIO = ImGui::GetPlatformIO();
            for (int i = 1; i < platformIO.Viewports.Size; i++)
            {
                ImGuiViewport* imguiViewport = platformIO.Viewports[i];
                if (imguiViewport->ID == *static_cast<ImGuiID*>(userData) && imguiViewport->DrawData != nullptr)
                {
                    ImguiDrawFunction(cmdBuf, viewport, imguiViewport->DrawData, state.windowPipeline);
                }
            }
            IndexT currentBuffer = CoreGraphics::GetBufferedFrameIndex();
            CoreGraphics::BufferFlush(state.vbos[currentBuffer]);
            CoreGraphics::BufferFlush(state.ibos[currentBuffer]);
        });

    SizeT largestWidth = mode.GetWidth(), largestHeight = mode.GetHeight();
    for (const auto& monitor : monitors)
    {
        largestWidth = Math::max(largestWidth, (SizeT)monitor.width);
        largestHeight = Math::max(largestHeight, (SizeT)monitor.height);
    }
    FrameScript_imguiwindow::Initialize(largestWidth, largestHeight);
    FrameScript_imguiwindow::SetupPipelines();

    ImGuiWindowHandle* wndHandle = new ImGuiWindowHandle;
    wndHandle->wnd = CoreGraphics::MainWindow;
    platform_io.Viewports[0]->PlatformHandle = reinterpret_cast<void*>(wndHandle);
    
#endif // IMGUI_HAS_VIEWPORT

    // load default font
    ImFontConfig config;
    config.PixelSnapH = true;
    config.OversampleH = 0;
    config.OversampleV = 0;


    IO::URI mainFontPath = IO::URI("tool:syswork/data/fonts/Roboto-Regular.ttf");
    IO::URI boldFontPath = IO::URI("tool:syswork/data/fonts/Roboto-Bold.ttf");
    IO::URI italicFontPath = IO::URI("tool:syswork/data/fonts/Roboto-Italic.ttf");
    ImguiFont = io.Fonts->AddFontFromFileTTF(mainFontPath.LocalPath().AsCharPtr(), scaleFactor * 14, &config);
    ImguiBoldFont = io.Fonts->AddFontFromFileTTF(boldFontPath.LocalPath().AsCharPtr(), scaleFactor * 14, &config);
    ImguiItFont = io.Fonts->AddFontFromFileTTF(italicFontPath.LocalPath().AsCharPtr(), scaleFactor * 14, &config);

    if (!App::GameApplication::IsEditorEnabled())
    {
        // load settings from disk. If we don't do this here we need to
        // run an entire frame before being able to create or load settings
        if (!IO::FileExists("imgui.ini"))
        {
            ImGui::SaveIniSettingsToDisk("imgui.ini");
        }
        ImGui::LoadIniSettingsFromDisk("imgui.ini");
    }
}

//------------------------------------------------------------------------------
/**
*/
ImGuiStyle&
ImguiContext::GetBaseStyle()
{
    return state.baseStyle;
}

//------------------------------------------------------------------------------
/**
*/
float
ImguiContext::GetStyleScale()
{
    return state.styleScale;
}

//------------------------------------------------------------------------------
/**
*/
void
ImguiContext::ApplyBaseStyle()
{
    ImGuiStyle& style = ImGui::GetStyle();
    const float alpha = style.Alpha;    // driven by the ui_opacity cvar, don't clobber it
    style = state.baseStyle;
    style.ScaleAllSizes(state.styleScale);
    style.Alpha = alpha;
}

//------------------------------------------------------------------------------
/**
*/
void
ImguiContext::Discard()
{
    IO::URI userEditorIni = IO::URI(EditorUIPath);
    Util::String path = userEditorIni.LocalPath();
    IO::CreateDirectory("user:nebula/editor/");
    if (IO::FileExists(userEditorIni))
    {
        ImGui::SaveIniSettingsToDisk(userEditorIni.LocalPath().AsCharPtr());
    }

    IndexT i;
    for (i = 0; i < state.vbos.Size(); i++)
    {
        CoreGraphics::BufferUnmap(state.vbos[i]);
        CoreGraphics::BufferUnmap(state.ibos[i]);

        CoreGraphics::DestroyBuffer(state.vbos[i]);
        CoreGraphics::DestroyBuffer(state.ibos[i]);

        state.vertexPtrs[i] = nullptr;
        state.indexPtrs[i] = nullptr;
    }

    Input::InputServer::Instance()->RemoveInputHandler(state.inputHandler.upcast<InputHandler>());
    state.inputHandler = nullptr;

    CoreGraphics::DisplayDevice::Instance()->RemoveEventHandler(state.displayEventHandler.upcast<CoreGraphics::DisplayEventHandler>());
    state.displayEventHandler = nullptr;

#ifdef IMGUI_HAS_VIEWPORT
    /// The main window is handled by nebula
    ImGuiPlatformIO& platform_io = ImGui::GetPlatformIO();
    delete static_cast<ImGuiWindowHandle*>(platform_io.Viewports[0]->PlatformHandle);
    platform_io.Viewports[0]->PlatformWindowCreated = false;
    platform_io.Viewports[0]->PlatformHandle = nullptr;
#endif
    ImGui::DestroyPlatformWindows();
    ImGui::DestroyContext();
}


//------------------------------------------------------------------------------
/**
*/
bool
ImguiContext::HandleInput(const Input::InputEvent& event)
{
    ImGuiIO& io = ImGui::GetIO();

    switch (event.GetType())
    {
    case InputEvent::KeyDown:
        io.AddKeyEvent(NebulaToImguiKeyCodes[event.GetKey()], true);
        // sent as events, ImGui overwrites io.KeyCtrl and the others with what these say every frame
        io.AddKeyEvent(ImGuiMod_Ctrl, (event.GetMods() & Modifier::ControlModifier) != 0);
        io.AddKeyEvent(ImGuiMod_Shift, (event.GetMods() & Modifier::ShiftModifier) != 0);
        io.AddKeyEvent(ImGuiMod_Alt, (event.GetMods() & Modifier::AltModifier) != 0);
        io.AddKeyEvent(ImGuiMod_Super, (event.GetMods() & Modifier::SuperModifier) != 0);

        // A text field takes the key first. What it did not take goes to the callback, which is what
        // lets a keybind run while a UI window has focus but no field in it
        if (!io.WantTextInput && keyCallback.IsValid())
        {
            if (keyCallback(event.GetKey(), true, event.GetMods()))
                return true;
        }

        return io.WantCaptureKeyboard && !GameTakesInput();
    case InputEvent::KeyUp:
    {
        io.AddKeyEvent(NebulaToImguiKeyCodes[event.GetKey()], false);
        const Modifier::Code held = event.GetMods() & ~Modifier::FromKey(event.GetKey());
        io.AddKeyEvent(ImGuiMod_Ctrl, (held & Modifier::ControlModifier) != 0);
        io.AddKeyEvent(ImGuiMod_Shift, (held & Modifier::ShiftModifier) != 0);
        io.AddKeyEvent(ImGuiMod_Alt, (held & Modifier::AltModifier) != 0);
        io.AddKeyEvent(ImGuiMod_Super, (held & Modifier::SuperModifier) != 0);
        return io.WantCaptureKeyboard;                                  // not a bug, this allows keys to be let go even if we are over the UI
    }
    case InputEvent::Character:
    {
        char c = event.GetChar();

        // ignore backspace as a character
        if (c > 0 && c < 0x10000)
        {
            const char chars[] = { c, '\0' };
            io.AddInputCharactersUTF8(chars);
        }
        return io.WantTextInput;
    }
    case InputEvent::MouseButtonDown:
        io.AddMouseButtonEvent(event.GetMouseButton(), true);
        return io.WantCaptureMouse && !GameTakesInput();
    case InputEvent::MouseButtonUp:
        io.AddMouseButtonEvent(event.GetMouseButton(), false);
        return false;                                   // not a bug, this allows keys to be let go even if we are over the UI
    case InputEvent::MouseWheelForward:
        io.MouseWheel = 1;
        return io.WantCaptureMouse && !GameTakesInput();
    case InputEvent::MouseWheelBackward:
        io.MouseWheel = -1;
        return io.WantCaptureMouse && !GameTakesInput();
    default: break;
    }

    return false;
}

//------------------------------------------------------------------------------
/**
*/
void
ImguiContext::OnViewportResized(const uint framescriptHash, SizeT width, SizeT height)
{

}

//------------------------------------------------------------------------------
/**
*/
void
ImguiContext::NewFrame(const Graphics::FrameContext& ctx)
{
    // UI has a window or it has nothing: its inputs, size and draw data all belong to the window,
    // so a windowless run leaves ImGui between frames and out of the way
    if (CoreGraphics::MainWindow == CoreGraphics::InvalidWindowId)
        return;

    ImGuiIO& io = ImGui::GetIO();

    CoreGraphics::DisplayMode mode = CoreGraphics::WindowGetDisplayMode(CoreGraphics::MainWindow);
    io.DisplaySize = ImVec2((float)mode.GetWidth(), (float)mode.GetHeight());

    // Monitors come and go, and resizing the main window can change the pixels they are measured in
    UpdateImguiMonitors(CoreGraphics::DisplayDevice::Instance()->GetMonitors(), mode.GetContentScale());

    ImGuiID hovered = 0;
    ImGuiPlatformIO& platform_io = ImGui::GetPlatformIO();
    for (int i = 0; i < platform_io.Viewports.Size; i++)
    {
        ImGuiViewport* vp = platform_io.Viewports[i];
        auto* handle = static_cast<ImGuiWindowHandle*>(vp->PlatformHandle);
        if (handle == nullptr)
            continue;

        // A viewport without inputs is the one being dragged. It is under the cursor, but the
        // viewport that counts is the one below it, which is where the window would dock
        if (vp->Flags & ImGuiViewportFlags_NoInputs)
        {
            continue;
        }
        if (CoreGraphics::WindowIsHovered(handle->wnd))
            hovered = vp->ID;
    }
    io.AddMouseViewportEvent(hovered);

    // The window manager has the last word on where a window goes, and may put it somewhere other
    // than asked, for instance to keep it inside the screen. What it reports back can be among the
    // events ignored as ImGui's own, and then ImGui keeps a place the window is not at. Every click is
    // then off by the difference, which is what makes the top of a window, its title bar, miss. Once
    // ImGui has left a window alone for a few frames, where it really is is read back
    const int frame = ImGui::GetFrameCount();
    for (int i = 1; i < platform_io.Viewports.Size; i++)
    {
        ImGuiViewport* vp = platform_io.Viewports[i];
        auto* handle = static_cast<ImGuiWindowHandle*>(vp->PlatformHandle);
        if (handle == nullptr || !vp->PlatformWindowCreated)
        {
            continue;
        }

        if (frame > handle->ownPosFrame + ImGuiWindowEchoFrames)
        {
            const Math::int2 pos = CoreGraphics::WindowGetPosition(handle->wnd);
            if ((float)pos.x != vp->Pos.x || (float)pos.y != vp->Pos.y)
            {
                vp->PlatformRequestMove = true;
            }
        }
        if (frame > handle->ownSizeFrame + ImGuiWindowEchoFrames)
        {
            const Math::int2 size = CoreGraphics::WindowGetSize(handle->wnd);
            if (size.x > 0 && size.y > 0 && ((float)size.x != vp->Size.x || (float)size.y != vp->Size.y))
            {
                vp->PlatformRequestResize = true;
            }
        }
    }

    io.DeltaTime = ctx.frameTime;
    ImGui::GetStyle().Alpha = Core::CVarReadFloat(ui_opacity);
    ImGui::NewFrame();
    FocusDetachedWindow();

    TotalIndicesThisFrame = 0;
    TotalVerticesThisFrame = 0;
    VertexBufferOffset = 0;
    IndexBufferOffset = 0;
    VertexOffset = 0;
    IndexOffset = 0;
    PrimitiveIndexOffset = 0;
}

//------------------------------------------------------------------------------
/**
*/
void
ImguiContext::EndFrame(const Graphics::FrameContext& ctx)
{
    ImGui::EndFrame();
    ImguiDragAndDropFiles.Clear();
}

//------------------------------------------------------------------------------
/**
*/
Ids::Id32
AllocateImguiTextureId(const ImguiTextureId& data)
{
    // ImGui reads a texture id of 0 as no texture, so index 0 is not handed out
    Ids::Id32 id = ImguiTextureIdAllocator.Alloc();
    if (id == 0)
        id = ImguiTextureIdAllocator.Alloc();

    ImguiTextureIdAllocator.Set(id, data);
    return id;
}

//------------------------------------------------------------------------------
/**
*/
void
SetImguiTextureIdData(Ids::Id32 id, const ImguiTextureId& data)
{
    ImguiTextureIdAllocator.Set(id, data);
}

//------------------------------------------------------------------------------
/**
*/
void
DeallocateImguiTextureId(Ids::Id32 id)
{
    ImguiTextureIdAllocator.Dealloc(id);
}

//------------------------------------------------------------------------------
/**
*/
void
ImGuiCloseButton(bool& toggle, int id)
{
    ImDrawList* draw_list = ImGui::GetWindowDrawList();

    // Close button
    ImGui::SameLine();
    ImFont* font = ImGui::GetFont();
    ImGuiStyle& style = ImGui::GetStyle();
    ImVec2 closeButtonSize = ImVec2(style.FontSizeBase, style.FontSizeBase) + style.FramePadding * 2.0f;
    ImGui::Dummy(ImVec2(ImGui::GetContentRegionAvail().x - closeButtonSize.x, 0.0f));
    ImGui::SameLine();
    ImGui::PushID(id + 0xAAA);
    float cross_extent = style.FontSizeBase * 0.5f * 0.7071f - 1.0f;
    ImVec2 closeButtonBegin = ImGui::GetCursorScreenPos();
    ImVec2 closeButtonEnd = closeButtonBegin + closeButtonSize;
    ImVec2 center = (closeButtonBegin + closeButtonEnd) * 0.5f;
    center -= ImVec2(0.5f, 0.5f);
    //ImGui::SetCursorPos(closeButtonBegin - closeButtonSize * 0.5f);
    if (ImGui::InvisibleButton("", closeButtonSize))
    {
        toggle = !toggle;
    }
    if (ImGui::IsItemHovered())
    {
        ImU32 col = ImGui::GetColorU32(ImGuiCol_ButtonHovered);
        draw_list->AddCircleFilled(center + ImVec2(0.5f, 0.5f), style.FontSizeBase * 0.5f, col);
    }
    ImU32 cross_col = ImGui::GetColorU32(ImGuiCol_Text);
    draw_list->AddLine(center + ImVec2(+cross_extent, +cross_extent), center + ImVec2(-cross_extent, -cross_extent), cross_col, 1.0f);
    draw_list->AddLine(center + ImVec2(+cross_extent, -cross_extent), center + ImVec2(-cross_extent, +cross_extent), cross_col, 1.0f);
    ImGui::PopID();
}

//------------------------------------------------------------------------------
/**
*/
bool
ImGuiToggleButton(const char* label, bool toggle)
{
    if (toggle)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyle().Colors[ImGuiCol_ButtonActive]);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::GetStyle().Colors[ImGuiCol_ButtonActive]);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::GetStyle().Colors[ImGuiCol_ButtonActive]);
    }

    bool pressed = ImGui::Button(label);

    if (toggle)
        ImGui::PopStyleColor(3);

    return pressed;
}

//------------------------------------------------------------------------------
/**
*/
void
ImGuiSpinner(const char* label, float radius, float thickness)
{
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems)
        return;

    const ImGuiID id = window->GetID(label);

    ImVec2 pos = window->DC.CursorPos;
    ImVec2 size(radius * 2.0f, radius * 2.0f);
    ImGui::ItemSize(size);
    if (!ImGui::ItemAdd(ImRect(pos, pos + size), id))
        return;

    const ImVec2 center = pos + ImVec2(radius, radius);
    ImDrawList* draw = window->DrawList;

    const int segments = 48;
    const float arc = IM_PI * 1.5f;
    const float rotation = (float)ImGui::GetTime() * 5.0f;
    const ImVec4 color = ImGui::GetStyleColorVec4(ImGuiCol_ButtonHovered);

    ImVec2 previous = center + ImVec2(ImCos(rotation) * radius, ImSin(rotation) * radius);
    for (int i = 1; i <= segments; ++i)
    {
        float t = (float)i / (float)segments;
        float angle = rotation + arc * t;
        ImVec2 point = center + ImVec2(ImCos(angle) * radius, ImSin(angle) * radius);
        float fade = t * t;
        draw->AddLine(previous, point, ImGui::ColorConvertFloat4ToU32(ImVec4(color.x, color.y, color.z, color.w * fade)), thickness);
        previous = point;
    }

    float headAngle = rotation + arc;
    ImVec2 head = center + ImVec2(ImCos(headAngle) * radius, ImSin(headAngle) * radius);
    draw->AddCircleFilled(head, thickness * 0.5f, ImGui::ColorConvertFloat4ToU32(color), 12);
}

} // namespace Dynui
