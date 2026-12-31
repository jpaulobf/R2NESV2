#pragma once

#include <SDL3/SDL.h>
#include "System/PauseState.h"
#include "FullscreenController.h"
#include <array>
#include <string>
#include <cstdint>
#include <filesystem>
#include <map>
#include <functional>
#include <memory>
#include <vector>
#include <cstddef>
#include "DebugWindowManager.h"
#include "TileViewer.h"
#include "PaletteViewer.h"
#include "RamViewer.h"
#include "Disassembler.h"
#include "OamViewer.h"
#include "Util/ConfigManager.h"
#include "KeyboardDialog.h"
#include "KeyboardConfig.h"
#include "ProfileStore.h"
#include <optional>
#include "Common/Common.h"
#include "Core/Cartridge/RomRegion.h"
#include "VideoLayout.h"
#include "imgui.h"
#include "MemoryAccess.h"
#include "VRamViewer.h"

namespace R2NES::Core
{
    class NtscShaderPipeline;
    class PPUGPU;
    struct VsSystem;
    class Window
    {
    public:
        // Dados de apresentação do menu, sem expor o gerenciador de cheats.
        struct CheatMenuEntry
        {
            std::string description;
            bool enabled = false;
            bool valid = false;
        };

        struct CheatMenuState
        {
            bool available = false;
            bool enabled = false;
            std::vector<CheatMenuEntry> entries;
        };

        void showBatteryMessage(const std::string &message);
        bool confirmBatteryImport(const std::string &message);
        // callbacks
        using KeyCallback = std::function<void(SDL_Keycode, bool)>;
        using VSyncCallback = std::function<void(bool)>;
        using VolumeCallback = std::function<void(size_t, int)>;
        using SoundCallback = std::function<void(bool)>;
        using Pulse1Callback = std::function<void(bool)>;
        using Pulse2Callback = std::function<void(bool)>;
        using TriangleCallback = std::function<void(bool)>;
        using NoiseCallback = std::function<void(bool)>;
        using DMCCallback = std::function<void(bool)>;
        using FFCallback = std::function<void(bool)>;
        using RewindCallback = std::function<void(bool)>;
        using UnlimitedSpritesCallback = std::function<void(bool)>;
        using PauseCallback = std::function<void(bool)>;
        using ControllerCallback = std::function<void(int, SDL_GamepadButton, bool)>;
        using ControllerTriggerCallback = std::function<void(int, SDL_GamepadAxis, bool)>;
        using SaveCallback = std::function<void(bool)>;
        using LoadCallback = std::function<void(bool)>;
        using SaveSlotCallback = std::function<void(int)>;
        using PaletteCallback = std::function<void(PaletteType)>;
        using InvertBAYBCallback = std::function<void(bool)>;
        using UseZapperCallback = std::function<void(bool)>;
        using TilesCallback = std::function<void(bool)>;
        using SpritesCallback = std::function<void(bool)>;
        using RegionCallback = std::function<void(bool)>;
        void setRegionCallback(RegionCallback cb) { regionCallback = cb; }
        using CPUOverclockCallback = std::function<void(bool, float)>;
        using CheatMenuCallback = std::function<CheatMenuState()>;
        using CheatsEnabledCallback = std::function<void(bool)>;
        using CheatEntryEnabledCallback = std::function<void(std::size_t, bool)>;

        void setVsMenuCallback(std::function<VsSystem *()> cb) { vsMenuCallback = std::move(cb); }
        void setCheatMenuCallback(CheatMenuCallback cb) { cheatMenuCallback = cb; }
        void setCheatsEnabledCallback(CheatsEnabledCallback cb) { cheatsEnabledCallback = cb; }
        void setCheatEntryEnabledCallback(CheatEntryEnabledCallback cb) { cheatEntryEnabledCallback = cb; }

        /* Construtor da classe Window: inicializa a janela SDL, o renderer e as texturas. */
        Window(const std::string &title, int width, int height, int scale);

        /* Destrutor da classe Window: libera os recursos do SDL, ImGui e fecha os controles. */
        ~Window();

        // Entrega à Engine o mapeamento carregado e as alterações confirmadas.
        void setKeyboardMappingCallback(std::function<void(const R2Keyboard::Mapping &)> callback);

        /* Define a função de callback para eventos de teclado. */
        void setKeyCallback(KeyCallback cb) { keyCallback = cb; }

        /* Define a função de callback para mudanças no estado do VSync. */
        void setVSyncCallback(VSyncCallback cb) { vsyncCallback = cb; }

        /* Define a função de callback para habilitar ou desabilitar o som */
        void setVolumeCallback(VolumeCallback cb) { volumeCallback = cb; }
        void setSoundCallback(SoundCallback cb) { soundCallback = cb; }

        /* Define a função de callback para habilitar ou desabilitar o canal pulse1 */
        void setPulse1Callback(Pulse1Callback cb) { pulse1Callback = cb; }

        /* Define a função de callback para habilitar ou desabilitar o canal pulse2 */
        void setPulse2Callback(Pulse2Callback cb) { pulse2Callback = cb; }

        /* Define a função de callback para habilitar ou desabilitar o canal triangle */
        void setTriangleCallback(TriangleCallback cb) { triangleCallback = cb; }

        /* Define a função de callback para habilitar ou desabilitar o canal noise */
        void setNoiseCallback(NoiseCallback cb) { noiseCallback = cb; }

        /* Define a função de callback para habilitar ou desabilitar o canal dmc */
        void setDMCCallback(DMCCallback cb) { dmcCallback = cb; }

        /* Define a função de callback para o estado de Fast Forward. */
        void setFFCallback(FFCallback cb) { ffCallback = cb; }

        /* Define a função de callback para o estado de Rewind. */
        void setRewindCallback(RewindCallback cb) { rewindCallback = cb; }

        /* Define a função de callback para o recurso de Unlimited Sprites. */
        void setUnlimitedSpritesCallback(UnlimitedSpritesCallback cb) { unlimitedSpritesCallback = cb; }

        /* Define a função de callback para o estado de Pause. */
        void setPauseCallback(PauseCallback cb) { pauseCallback = cb; }

        /* Define a função de callback para eventos de salvar. */
        void setSaveCallback(SaveCallback cb) { saveCallback = cb; }

        /* Define a função de callback para eventos de carregar. */
        void setLoadCallback(LoadCallback cb) { loadCallback = cb; }

        /* Define a função de callback para eventos de slot de salvamento. */
        void setSaveSlotCallback(SaveSlotCallback cb) { saveSlotCallback = cb; }

        /* Define a função de callback para eventos de botões do controle. */
        void setPlayerControllerCallback(std::function<void(int, bool)> cb) { playerControllerCallback = std::move(cb); }
        void setPlayerJoystick(int player, bool enabled);
        int playerForGamepad(int slot) const;

        void setControllerCallback(ControllerCallback cb) { controllerCallback = cb; }

        /* Define a função de callback para eventos de gatilho do controle. */
        void setControllerTriggerCallback(ControllerTriggerCallback cb) { controllerTriggerCallback = cb; }

        /* Define a função de callback para eventos de paleta. */
        void setPaletteCallback(PaletteCallback cb) { paletteCallback = cb; }

        /* Define a função de callback para o estado de inversão dos botões A e B. */
        void setInvertBAYBCallback(InvertBAYBCallback cb) { invertBAYBCallback = cb; }

        /* Define a função de callback para ativar ou desativar a Zapper. */
        void setUseZapperCallback(UseZapperCallback cb) { useZapperCallback = cb; }

        /* Define a função de callback para habilitar ou desabilitar a renderização de tiles. */
        void setTilesCallback(TilesCallback cb) { tilesCallback = cb; }

        /* Define a função de callback para habilitar ou desabilitar a renderização de sprites. */
        void setSpritesCallback(SpritesCallback cb) { spritesCallback = cb; }

        /* Define a função de callback para o estado de CPU Overclock. */
        void setCPUOverclockCallback(CPUOverclockCallback cb) { cpuOverclockCallback = cb; }

        // ---------------------------------

        /* Processa eventos do sistema (como o botão de fechar, entradas de teclado e mouse). */
        void pollEvents();
        bool isMinimized() const { return window && (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED); }
        void setDisplayTransitionCallback(std::function<void()> cb) { displayTransitionCallback = std::move(cb); }

        /* Atualiza a textura principal com os pixels da PPU e renderiza na tela. */
        void render(const uint32_t *pixels, float fps);
        bool prepareFrame(float fps);
        void presentFrame(const uint32_t *pixels, bool layers = false);
        ShaderType currentShader() const { return shader; }
        bool usesGpuLayers() const { return gpu && cartLoaded && !gpuFailed; }

        /* Atualiza os dados e renderiza a janela do Disassembler se estiver aberta. */
        void updateDisassembler(uint16_t pc, const std::map<uint16_t, std::string> &disassembly,
                                bool &stepByStep, bool &stepRequested, uint8_t a, uint8_t x, uint8_t y, uint8_t stkp, uint8_t status);

        /* Atualiza os pixels das Pattern Tables na janela do Tile Viewer. */
        void updateTileViewer(const uint32_t *pixels0, const uint32_t *pixels1);

        /* Atualiza os dados e renderiza a janela do Palette Viewer. */
        void updatePaletteViewer(const std::array<uint8_t, 32> &paletteTable, const uint32_t *systemPalette);

        /* Atualiza os dados e renderiza a janela do RamViewer se estiver aberta. */
        void updateRamViewer(const MemoryAccess &memory);

        /* Inicializa e exibe a janela do VRAM Viewer. */
        void openVramViewer();

        /* Atualiza os dados da VRAM na janela de debug. */
        void updateVramViewer(const MemoryAccess &memory);

        /* Inicializa e exibe a janela do OAM Viewer. */
        void openOamViewer();

        /* Atualiza os dados da OAM RAM na janela de debug. */
        void updateOamViewer(const std::array<uint8_t, 256> &oam);

        /* Mantido para compatibilidade; o menu ImGui é renderizado a cada quadro. */
        void createMenu();

        /* Retorna o caminho do arquivo ROM selecionado no diálogo de abertura. */
        std::string getSelectedPath() const { return selectedPath; }

        /* Retorna o estado atual das coordenadas e botões do mouse. */
        MouseState getMouseState() const { return mouseState; }

        /* Verifica se a janela do Disassembler está aberta. */
        bool isDisassemblerOpen() const { return debugWindowManager.isDisassemblerOpen(); }

        /* Verifica se a janela do Tile Viewer está aberta. */
        bool isTileViewerOpen() const { return debugWindowManager.isTileViewerOpen(); }

        /* Verifica se a janela do Palette Viewer está aberta. */
        bool isPaletteViewerOpen() const { return debugWindowManager.isPaletteViewerOpen(); }

        /* Verifica se a janela do VRAM Viewer está aberta. */
        bool isVramViewerOpen() const { return debugWindowManager.isVramViewerOpen(); }

        /* Verifica se a janela do OAM Viewer está aberta. */
        bool isOamViewerOpen() const { return debugWindowManager.isOamViewerOpen(); }

        /* Verifica se a janela do RamViewer está aberta. */
        bool isRamViewerOpen() const { return debugWindowManager.isRamViewerOpen(); }

        /* Verifica se houve um pedido de reset via menu. */
        bool isResetRequested() const { return resetRequested; }

        /* Limpa a flag de solicitação de reset. */
        void clearResetRequest() { resetRequested = false; }

        /* Verifica se houve um pedido de descarregamento (unload) de ROM via menu. */
        bool isUnloadRequested() const { return unloadRequested; }

        /* Limpa a flag de solicitação de descarregamento de ROM. */
        void clearUnloadRequest() { unloadRequested = false; }

        /* Limpa o caminho da ROM selecionada. */
        void clearSelectedPath() { selectedPath = ""; }

        /* Verifica se o VSync está habilitado. */
        bool isVSyncEnabled() const { return vsyncEnabled; }

        /* Define a preferência de VSync e aplica ao renderer. */
        void setVSync(bool enabled);

        /* Suspende o VSync durante fast-forward sem alterar a preferência do menu. */
        void setVSyncSuppressed(bool suppressed);

        /* Alterna o estado do VSync. */
        void toggleVSync() { setVSync(!vsyncEnabled); }

        /* Desabilita o VSync. */
        void vsyncOff() { setVSync(false); }

        /* Habilita o VSync. */
        void vsyncOn() { setVSync(true); }

        /* Verifica se o hack de Unlimited Sprites está habilitado. */
        bool isUnlimitedSpritesEnabled() const { return unlimitedSprites; }

        /* Ativa ou desativa o suporte a sprites ilimitados por scanline. */
        void setUnlimitedSprites(bool enabled);

        /* Desabilita o recurso de Unlimited Sprites. */
        void unlimitedSpritesOff() { setUnlimitedSprites(false); }

        /* Habilita o recurso de Unlimited Sprites. */
        void unlimitedSpritesOn() { setUnlimitedSprites(true); }

        /* Verifica se a inversão dos botões A e B está habilitada. */
        bool invertBAYBEnabled() const { return invertBAYB; }

        /* Ativa ou desativa a inversão dos botões A e B. */
        void setInvertBAYB(bool enabled);

        /* Desabilita a inversão dos botões A e B. */
        void invertBAYBOff() { setInvertBAYB(false); }

        /* Habilita a inversão dos botões A e B. */
        void invertBAYBOn() { setInvertBAYB(true); }

        /* Verifica se a inversão dos botões A e B está habilitada. */
        bool isInvertBAYBEnabled() const { return invertBAYB; }

        /* Verifica se o Fast Forward está habilitado nas configurações. */
        bool isFastForwardEnabled() const { return fastForwardEnabled; }

        /* Verifica se o Rewind está habilitado nas configurações. */
        bool isRewindEnabled() const { return rewindEnabled; }

        /* Define o estado do Fast Forward e notifica a engine. */
        void setFastForward(bool enabled);

        /* Define o estado do Rewind e notifica a engine. */
        void setRewind(bool enabled);

        /* Define o nível de precisão do Rewind: 0=Light, 1=Normal, 2=Precise */
        void setRewindPrecision(int level);

        /* Retorna o nível atual de precisão do Rewind. */
        int getRewindPrecision() const { return rewindPrecisionLevel; }

        /* Desativa o Fast Forward. */
        void fastForwardOff() { setFastForward(false); }

        /* Desativa o Rewind. */
        void rewindOff() { setRewind(false); }

        /* Ativa o Fast Forward. */
        void fastForwardOn() { setFastForward(true); }

        /* Ativa o Rewind. */
        void rewindOn() { setRewind(true); }

        /* Verifica se o hack de CPU Overclock está habilitado. */
        bool isCPUOverclockEnabled() const { return cpuOverclockEnabled; }

        /* Define o estado do CPU Overclock e notifica a engine. */
        void overclockCPUOn() { setCPUOverclock(true); }

        /* Desativa o CPU Overclock. */
        void overclockCPUOff() { setCPUOverclock(false); }

        /* Define o estado do CPU Overclock e notifica a engine. */
        void setCPUOverclock(bool enabled);

        /* Funções para configurar os componentes de som. */
        void setSound(bool enabled);
        void setPulse1(bool enabled);
        void setPulse2(bool enabled);
        void setTriangle(bool enabled);
        void setNoise(bool enabled);
        void setDMC(bool enabled);

        /* Verifica se o som está habilitado. */
        bool isSoundEnabled() const { return soundEnabled; }
        bool isPulse1Enabled() const { return pulse1Enabled; }
        bool isPulse2Enabled() const { return pulse2Enabled; }
        bool isTriangleEnabled() const { return triangleEnabled; }
        bool isNoiseEnabled() const { return noiseEnabled; }
        bool isDMCEnabled() const { return dmcEnabled; }

        /* Ativa o Som */
        void soundOn() { setSound(true); }
        void pulse1On() { setPulse1(true); }
        void pulse2On() { setPulse2(true); }
        void triangleOn() { setTriangle(true); }
        void noiseOn() { setNoise(true); }
        void dmcOn() { setDMC(true); }

        SDL_ScaleMode videoFilter() const;

        /* Funções para configurar o scanline. */
        void setScanlines(bool enabled);
        void scanlinesOff() { setScanlines(false); }
        void scanlinesOn() { setScanlines(true); }

        /* Funções para configurar o uso da Zapper. */
        void setUseZapper(bool enabled);
        void useZapperOff() { setUseZapper(false); }
        void useZapperOn() { setUseZapper(true); }

        /* Desativa o Som */
        void soundOff() { setSound(false); }
        void pulse1Off() { setPulse1(false); }
        void pulse2Off() { setPulse2(false); }
        void triangleOff() { setTriangle(false); }
        void noiseOff() { setNoise(false); }
        void dmcOff() { setDMC(false); }

        /* Verifica se a emulação está pausada. */
        bool isPaused() const { return paused; }
        bool isManuallyPaused() const { return pauseState.manual(); }

        // Alterar uma causa nunca substitui as demais.
        void setPaused(bool p)
        {
            pauseState.setManual(p);
            publishPause();
        }
        void setMinimizedPaused(bool p)
        {
            pauseState.setMinimized(p);
            publishPause();
        }

        /* Informa se há uma solicitação pendente para salvar estado. */
        bool getIsToSave() const { return isToSave; }

        /* Informa se há uma solicitação pendente para carregar estado. */
        bool getIsToLoad() const { return isToLoad; }

        /* Retorna o slot atualmente selecionado para save states. */
        int getSaveSlot() const { return saveSlot; }

        void initializeProfiles(std::filesystem::path directory = {});
        bool performProfile(ProfileAction action, ProfileScope scope);

        enum class AutoLoadScope
        {
            Global,
            CurrentGame
        };
        bool autoLoadEnabled(AutoLoadScope scope) const;
        bool canSetGameAutoLoad() const;
        bool setAutoLoad(AutoLoadScope scope, bool enabled);
        bool shouldAutoLoad() const;

        /* Solicita o salvamento de estado e notifica o callback correspondente. */
        void setSave(bool save)
        {
            isToSave = save;
            if (saveCallback)
                saveCallback(isToSave);
        }

        /* Solicita o carregamento de estado e notifica o callback correspondente. */
        void setLoad(bool load)
        {
            isToLoad = load;
            if (loadCallback)
                loadCallback(isToLoad);
        }

        /* Reseta as flags de solicitação de Save/Load. Chamado pela Engine após processar a operação. */
        void resetSaveLoadFlags()
        {
            isToSave = false;
            isToLoad = false;
        }

        /* Define o slot de save state e notifica seus consumidores. */
        void setSaveSlot(int slot)
        {
            saveSlot = slot;
            if (saveSlotCallback)
                saveSlotCallback(saveSlot);
        }

        /* Seleciona a paleta do sistema e a propaga à Engine. */
        void setPalettePreset(PaletteType preset)
        {
            palettePreset = preset;
            if (paletteCallback)
                paletteCallback(palettePreset);
        }

        /* Verifica se a janela principal foi fechada. */
        bool shouldClose() const { return closed; }

        /* Inicia a lógica de reset de janelas de debug e sinaliza a engine. */
        void reset();

        /* Inicia a lógica de fechamento de ferramentas e sinaliza o unload da ROM. */
        void unload();

        /* Configura a janela para o modo Fullscreen sem bordas esticando a imagem. */
        void windowBorderlessFullscreenStretch();

        /* Configura a janela para o modo Fullscreen sem bordas mantendo o aspecto 8:7. */
        void windowBorderlessFullscreen();

        /* Função genérica para configurar o modo de tela cheia sem bordas. */
        void setWindowBorderlessFullscreen(DisplayMode currentDisplayMode);
        void restoreFullscreenWindow();

        /* Atualiza o estado do cartucho e recria o menu para refletir as opções disponíveis. */
        void setCartLoaded(bool loaded, const std::string &romHash = {}, RomRegion region = RomRegion::Unknown)
        {
            cartLoaded = loaded;
            romRegion = loaded ? region : RomRegion::Unknown;
            gameAutoLoadKey = loaded && !romHash.empty() ? "auto_load_last_state_" + romHash : "";
            selectGameProfile(loaded ? romHash : "");
            this->createMenu();
        }

        /* Desmarca a Zapper no menu, caso esteja marcada. */
        void uncheckZapperMenu();

        /* Informa o nome da ROM carregada. */
        void setRomFile(const std::string &path) { romFile = path; }

        /* Retorna o nível de precisão do rewind atualmente configurado. */
        int getRewindPrecisionLevel() const { return rewindPrecisionLevel; }

    private:
        /* Redimensiona a janela principal multiplicando o tamanho base pelo fator informado. */
        void windowResize(int times);

        /* Abre o navegador de ROMs renderizado pelo Dear ImGui. */
        void openFileDialog();

        /* Renderiza a barra principal de menus e o navegador de arquivos. */
        void renderMenu();
        void renderSystemMenu();
        void renderDisplayMenu();
        void setVideoFilter(SDL_ScaleMode mode);
        R2Window::NesVideoLayout currentVideoLayout() const;
        void renderVideo(const uint32_t *pixels, bool layers);

        /* Renderiza o diálogo de seleção de arquivos. */
        void renderFileDialog();

        /* Atualiza o estado do menu de pausa com base na abertura do menu. */
        void updateMenuPause(bool menuOpen);

        /* Libera o estado de pausa do menu, possivelmente suspendendo até que o menu seja fechado. */
        void releaseMenuPause(bool suspendUntilClosed);

        /* Inicializa e exibe a janela de visualização de tiles (Pattern Tables). */
        void openTileViewer();

        /* Inicializa e exibe a janela do desensamblador de CPU. */
        void openDisassembler();

        /* Inicializa e exibe a janela do visualizador de paletas. */
        void openPaletteViewer();

        /* Inicializa e exibe a janela do RamViewer. */
        void openRamViewer();

        /* Funções para manipular os itens do menu de debug. */
        void uncheckAllDebugMenuItems();

        /* Seleciona o shader de pós-processamento usado na renderização. */
        void setShader(ShaderType shaderType);
        bool prepareShader(ShaderType type, PPUGPU *compute, std::string &error);

        /* Alterna a renderização de tiles e notifica a Engine. */
        void toggleTiles()
        {
            tilesEnabled = !tilesEnabled;
            if (tilesCallback)
                tilesCallback(tilesEnabled);
        }

        /* Alterna a renderização de sprites e notifica a Engine. */
        void toggleSprites()
        {
            spritesEnabled = !spritesEnabled;
            if (spritesCallback)
                spritesCallback(spritesEnabled);
        }

        /* Alterna o overclock da CPU e notifica a Engine. */
        void toggleCPUOverclock()
        {
            cpuOverclockEnabled = !cpuOverclockEnabled;
            if (cpuOverclockCallback)
                cpuOverclockCallback(cpuOverclockEnabled, cpuMultiplier);
        }

    private:
        void renderProfilesMenu();
        void selectGameProfile(const std::string &hash);
        Profile captureProfile() const;
        void applyProfile(const Profile &profile);
        void syncRegionPreference();
        std::optional<ProfileStore> profiles;
        std::optional<Profile> beforeGameProfile;
        std::optional<std::pair<ProfileAction, ProfileScope>> pendingProfile;
        bool preferredPal = false;
        bool emulatorZapper = false;
        void applyVSync(bool enabled);
        bool createRenderer(const char *driver, const char *caption);
        void applyPendingRenderer(bool persist = true);
        void detachGui();
        void releaseVideo();

        // Declarada antes dos viewers para que SDL_Quit execute após sua destruição.
        struct SDLSession
        {
            SDLSession();
            ~SDLSession();
            bool initialized = false;
        } sdlSession;

        SDL_Window *window = nullptr;
        FullscreenController fullscreenResolution;
        std::function<void()> displayTransitionCallback;
        SDL_Renderer *renderer = nullptr;
        std::string pendingRenderer;
        bool rendererFailed = false;
        std::unique_ptr<PPUGPU> gpu;
        std::string cpuRenderer;
        bool gpuFailed = false;
        SDL_Texture *texture = nullptr;
        SDL_Texture *shaderTexture = nullptr;
        int shaderTextureWidth = 0, shaderTextureHeight = 0;
        std::unique_ptr<NtscShaderPipeline> ntscShader;
        std::unique_ptr<NtscShaderPipeline> hq2Shader;
        std::unique_ptr<NtscShaderPipeline> scaleFxShader;
        std::unique_ptr<NtscShaderPipeline> crtShader;
        std::unique_ptr<NtscShaderPipeline> crt3dShader;
        std::vector<uint32_t> shaderPixels;
        ImGuiContext *imguiContext = nullptr;
        std::string selectedPath = "";

        MouseState mouseState;
        DebugWindowManager debugWindowManager;

        Util::ConfigManager configManager;
        KeyboardConfig keyboardConfig{configManager};
        R2Keyboard::KeyboardDialog keyboardDialog;
        std::function<void(const R2Keyboard::Mapping &)> keyboardMappingCallback;

        bool closed = false;
        bool resetRequested = false;
        bool unloadRequested = false;
        bool fileDialogOpen = false;
        std::filesystem::path fileDialogDirectory;
        int width, height, scale;

        std::string romFile = "";

        bool integerScaling = configManager.getValue("integer_scaling") == "1";

        // Valores Default Scanlines
        bool scanlines = false;
        int scanlinesTransparency = 5; // 0% a 100% (intensidade do preto)
        std::vector<uint32_t> postProcessBuffer;

        KeyCallback keyCallback = nullptr;
        ControllerCallback controllerCallback = nullptr;
        ControllerTriggerCallback controllerTriggerCallback = nullptr;
        VSyncCallback vsyncCallback = nullptr;
        UnlimitedSpritesCallback unlimitedSpritesCallback = nullptr;
        PauseCallback pauseCallback = nullptr;
        FFCallback ffCallback = nullptr;
        RewindCallback rewindCallback = nullptr;
        VolumeCallback volumeCallback = nullptr;
        SoundCallback soundCallback = nullptr;
        Pulse1Callback pulse1Callback = nullptr;
        Pulse2Callback pulse2Callback = nullptr;
        TriangleCallback triangleCallback = nullptr;
        NoiseCallback noiseCallback = nullptr;
        DMCCallback dmcCallback = nullptr;
        SaveCallback saveCallback = nullptr;
        LoadCallback loadCallback = nullptr;
        SaveSlotCallback saveSlotCallback = nullptr;
        PaletteCallback paletteCallback = nullptr;
        InvertBAYBCallback invertBAYBCallback = nullptr;
        UseZapperCallback useZapperCallback = nullptr;
        TilesCallback tilesCallback = nullptr;
        SpritesCallback spritesCallback = nullptr;
        RegionCallback regionCallback = nullptr;
        RomRegion romRegion = RomRegion::Unknown;
        RegionMode regionMode = RegionMode::Auto;
        CPUOverclockCallback cpuOverclockCallback = nullptr;
        std::function<VsSystem *()> vsMenuCallback;
        void renderVsMenu(VsSystem &vs);
        CheatMenuCallback cheatMenuCallback = nullptr;
        CheatsEnabledCallback cheatsEnabledCallback = nullptr;
        CheatEntryEnabledCallback cheatEntryEnabledCallback = nullptr;

        // Suporte para até 2 controles
        SDL_Gamepad *controllers[2] = {nullptr, nullptr};
        bool playerJoystick[2] = {false, false};
        std::function<void(int, bool)> playerControllerCallback;
        void releaseGamepad(int player);

        // Membros para gerenciamento do modo de exibição
        DisplayMode currentDisplayMode = DisplayMode::WINDOWED;

        // Configurações de paleta
        PaletteType palettePreset = PaletteType::DEFAULT;

        // Armazena o último estado da janela para restauração
        int lastWindowedX = SDL_WINDOWPOS_CENTERED, lastWindowedY = SDL_WINDOWPOS_CENTERED, lastWindowedW = 0, lastWindowedH = 0;
        int currentWindowX = 3;
        bool unlimitedSprites = true;
        bool vsyncEnabled = true;
        bool vsyncSuppressed = false;
        bool rendererVsyncEnabled = false;
        std::array<int, 6> audioVolumes{{100, 100, 100, 100, 100, 100}};
        bool soundEnabled = true;
        bool uncappedSpeed = false;
        bool fastForwardEnabled = true;
        bool rewindEnabled = false;
        int rewindPrecisionLevel = 1;
        R2NES::System::PauseState pauseState;
        void publishPause()
        {
            const bool next = pauseState.paused();
            if (next == paused)
                return;
            paused = next;
            if (pauseCallback)
                pauseCallback(paused);
        }
        bool paused = false;
        bool menuPauseActive = false;
        bool menuPauseSuspendedUntilClose = false;
        bool useZapper = false;

        // Configurações de áudio para cada canal
        bool pulse1Enabled = true;
        bool pulse2Enabled = true;
        bool triangleEnabled = true;
        bool noiseEnabled = true;
        bool dmcEnabled = true;

        // Flags para gerenciamento de Save/Load
        bool isToSave = false;
        bool isToLoad = false;
        int saveSlot = 1;
        bool cropOverscan = false;
        bool fullCropOverscan = true;

        // Verifica se o cartucho foi introduzido e lido
        bool cartLoaded = false;
        static constexpr const char *globalAutoLoadKey = "auto_load_last_state";
        std::string gameAutoLoadKey;

        // Configuração para inversão dos botões A e B
        bool invertBAYB = false;

        // Current Shader
        ShaderType shader = ShaderType::NONE;

        bool tilesEnabled = true;
        bool spritesEnabled = true;

        // Flag para habilitar ou desabilitar o hack de CPU Overclock
        bool cpuOverclockEnabled = false;
        float cpuMultiplier = 1.0f;
    };
}