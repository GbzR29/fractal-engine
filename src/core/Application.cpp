#include "Application.hpp"
#include "Window.hpp"
#include "InputManager.hpp"
#include "EditorViewport.hpp"
#include "GameViewport.hpp"
#include "Editor.hpp"
#include "EditorTheme.hpp"
#include "AssetLoader.hpp"
#include "SceneRenderer.hpp"
#include "SkyRenderer.hpp"
#include "LuaScriptEngine.hpp"
#include "AudioEngine.hpp"
#include "Platform.hpp"
#include "Project.hpp"
#include "ProjectManager.hpp"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>

#ifdef FE_HAS_IMGUIZMO
#include <ImGuizmo.h>
#endif

Application* Application::s_Instance = nullptr;

Application::Application() { s_Instance = this; }
Application::~Application() {}

bool Application::Init(int argc, char** argv)
{
    // ── Janela ────────────────────────────────────────────────────────────────
    WindowProps props;
    props.Title  = "FractalEngine";
    props.Width  = 1280;
    props.Height = 720;

    m_Window = std::make_unique<Window>();
    if (!m_Window->Init(props))
    {
        std::cerr << "[Application] Falha ao criar a janela.\n";
        return false;
    }

    // ── Input ─────────────────────────────────────────────────────────────────
    m_InputManager = std::make_unique<InputManager>();
    m_InputManager->Init(m_Window->GetNativeWindow());

    // Antes do ImGui: as fontes do editor moram nos arquivos do engine (assets/fonts)
    if (const char* envRoot = std::getenv("FRACTAL_ENGINE_ASSETS"))
        AssetLoader::setEngineRoot(envRoot);

    // ── ImGui ─────────────────────────────────────────────────────────────────
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

    // O layout das janelas é do usuário, não do projeto nem da pasta de onde o
    // exe foi chamado (antes o imgui.ini caía no diretório atual).
    static const std::string s_IniPath = Platform::ToUtf8(Platform::UserDataDir() / "imgui.ini");
    io.IniFilename = s_IniPath.c_str();

    EditorTheme::LoadFonts(AssetLoader::engineRoot() / "fonts");
    EditorTheme::Apply();

    // Monitores com escala do Windows > 100%: aumenta fonte e espaçamentos juntos
    {
        float xscale = 1.0f, yscale = 1.0f;
        glfwGetWindowContentScale(m_Window->GetNativeWindow(), &xscale, &yscale);
        if (xscale > 1.01f) {
            ImGuiStyle& style = ImGui::GetStyle();
            style.ScaleAllSizes(xscale);
            style.FontScaleDpi = xscale;
        }
    }

    ImGui_ImplGlfw_InitForOpenGL(m_Window->GetNativeWindow(), true);
    ImGui_ImplOpenGL3_Init("#version 460");
    std::cout << "[ImGui] " << IMGUI_VERSION << " inicializado.\n";

    // ── Viewports ─────────────────────────────────────────────────────────────
    m_SceneViewport = std::make_unique<EditorViewport>();
    if (!m_SceneViewport->Init(1280, 720))
    {
        std::cerr << "[Application] Falha ao inicializar SceneViewport.\n";
        return false;
    }

    m_GameViewport = std::make_unique<GameViewport>();
    m_GameViewport->Init(1280, 720);

    // ── SceneRenderer + SkyRenderer (shaders PBR, arquivos do engine) ────────
    const std::string shaderDir = (AssetLoader::engineRoot() / "shaders").string();

    m_SceneRenderer = std::make_unique<SceneRenderer>();
    if (!m_SceneRenderer->Init(shaderDir))
        std::cerr << "[Application] SceneRenderer sem shaders — render desativado.\n";

    m_SkyRenderer = std::make_unique<SkyRenderer>();
    if (!m_SkyRenderer->Init(shaderDir))
        std::cerr << "[Application] SkyRenderer sem shaders — ceu desativado.\n";

    m_ScriptEngine = std::make_unique<LuaScriptEngine>();
    if (!m_ScriptEngine->Init())
        std::cerr << "[Application] ScriptEngine: " << m_ScriptEngine->GetLastError() << "\n";
    m_ScriptEngine->SetInputManager(m_InputManager.get());

    m_AudioEngine = std::make_unique<AudioEngine>();
    if (!m_AudioEngine->Init())
        std::cerr << "[Application] AudioEngine: " << m_AudioEngine->GetLastError() << "\n";

    // ── Projeto: o editor só existe depois que um projeto é escolhido ────────
    m_ProjectManager = std::make_unique<ProjectManager>();

    const std::vector<std::string> args = Platform::CommandLineArgs(argc, argv);
    if (!args.empty()) {
        ProjectInfo project;
        std::string err;
        if (Project::Load(Platform::FromUtf8(args[0]), project, &err)) OpenProject(project);
        else                                                           m_ProjectManager->ShowError(err);
    }

    m_Running = true;
    return true;
}

void Application::OpenProject(const ProjectInfo& project)
{
    CloseProject();

    AssetLoader::setAssetsRoot(project.AssetsDir());
    Project::SetCurrent(project);
    m_ProjectManager->MarkOpened(project);

    m_Editor = std::make_unique<Editor>();
    m_Editor->SetScriptEngine(m_ScriptEngine.get());
    m_Editor->SetAudioEngine(m_AudioEngine.get());
    m_Editor->OpenStartupScene();
    m_WasPlaying = false;

    const std::string title = "FractalEngine - " + project.Name;
    glfwSetWindowTitle(m_Window->GetNativeWindow(), title.c_str());
}

void Application::CloseProject()
{
    if (!m_Editor) return;

    if (m_WasPlaying) {
        m_ScriptEngine->OnStop(m_Editor->GetEntities());
        m_WasPlaying = false;
    }
    // O callback de log aponta para o editor que vai ser destruído
    m_ScriptEngine->SetLogCallback(nullptr);
    m_Editor.reset();

    Project::ClearCurrent();
    m_ProjectManager->Reload();
    glfwSetWindowTitle(m_Window->GetNativeWindow(), "FractalEngine");
}

void Application::Run()
{
    while (m_Running)
    {
        // Fechar a janela passa pelo editor: com scripts não salvos ele cancela
        // o fechamento e abre o diálogo "salvar antes de sair?".
        if (m_Window->ShouldClose()) {
            if (!m_Editor || m_Editor->RequestClose()) break;
            glfwSetWindowShouldClose(m_Window->GetNativeWindow(), GLFW_FALSE);
        }

        float currentFrame = static_cast<float>(glfwGetTime());
        float deltaTime    = currentFrame - m_LastFrame;
        m_LastFrame        = currentFrame;
        // O 1º frame mede o tempo desde glfwInit, e um hitch (arrastar a janela,
        // breakpoint) não deve teletransportar a simulação.
        deltaTime = std::min(deltaTime, 0.1f);

        m_InputManager->Poll();

        flushPendingAssetLoads();

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

#ifdef FE_HAS_IMGUIZMO
        ImGuizmo::BeginFrame();
        ImGuizmo::SetOrthographic(false);
#endif

        Update(deltaTime);

        // Renderiza as duas cenas nos seus FBOs
        RenderScene(deltaTime);
        RenderGame(deltaTime);

        // Volta para o framebuffer padrão (fundo do editor)
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glClearColor(0.08f, 0.08f, 0.09f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        // UI
        RenderImGui(deltaTime);

        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        m_Window->SwapBuffers();
    }
}

void Application::Update(float deltaTime)
{
    if (!m_Editor) return;

    // Scripting — roda scripts durante o Play
    const bool isPlaying = m_Editor->IsPlaying();
    const bool isPaused  = m_Editor->IsPaused();
    const bool step      = m_Editor->ConsumeStepRequest();

    const float simDt = isPaused ? (1.0f / 60.0f) : deltaTime;   // Step avança um frame fixo

    if (isPlaying && !m_WasPlaying)
        m_ScriptEngine->OnStart(m_Editor->GetEntities());
    else if (!isPlaying && m_WasPlaying)
        m_ScriptEngine->OnStop(m_Editor->GetEntities());
    else if (isPlaying && (!isPaused || step))
        m_ScriptEngine->OnUpdate(m_Editor->GetEntities(), simDt);

    m_WasPlaying = isPlaying;

    m_AudioEngine->Update(m_Editor->GetEntities());
}

void Application::RenderScene(float deltaTime)
{
    (void)deltaTime;
    if (!m_Editor) return;

    // ── Atualiza luz direcional a partir da cena ──────────────────────────────
    // Sem luz na cena volta ao sol padrão; antes ficava a última luz apagada.
    m_SceneRenderer->ResetSun();
    for (const auto& e : m_Editor->GetEntities()) {
        if (e->Active && e->HasDirectionalLight()) {
            const auto& dl  = *e->DirectionalLight;
            const auto& rot = e->Transform.Rotation;

            // Converte Rotation (Euler em graus) em direção world-space
            // -Y no espaço local = "para baixo" = sol no zênite com rot=(0,0,0)
            glm::mat4 rotMat = glm::mat4(1.0f);
            rotMat = glm::rotate(rotMat, glm::radians(rot.x), {1,0,0});
            rotMat = glm::rotate(rotMat, glm::radians(rot.y), {0,1,0});
            rotMat = glm::rotate(rotMat, glm::radians(rot.z), {0,0,1});

            // uLightDir no shader = direção DA SUPERFÍCIE para a luz (negativa do sentido da luz)
            glm::vec3 lightDown = glm::normalize(glm::vec3(rotMat * glm::vec4(0,-1,0,0)));
            m_SceneRenderer->SetSunDirection(-lightDown);   // aponta para cima = em direção ao sol
            m_SceneRenderer->SetSunColor(dl.Color * dl.Intensity);
            break;
        }
    }

    // ── Viewport de edição: céu → entidades → grid ────────────────────────────
    m_SceneViewport->BindFramebuffer();
    {
        glEnable(GL_DEPTH_TEST);

        auto& cam = m_SceneViewport->GetCamera();
        m_SkyRenderer->Draw(cam.GetViewMatrix(), cam.GetProjectionMatrix());

        m_SceneRenderer->RenderEntities(
            m_Editor->GetEntities(),
            cam.GetViewMatrix(),
            cam.GetProjectionMatrix(),
            cam.GetPosition()
        );

        // Outline ao redor da entidade selecionada
        SceneEntity* sel = m_Editor->GetSelectedEntity();
        if (sel)
            m_SceneRenderer->RenderOutline(*sel, cam.GetViewMatrix(), cam.GetProjectionMatrix());

        // Grid por último (semi-transparente)
        m_SceneViewport->DrawGrid();
    }
    m_SceneViewport->UnbindFramebuffer();
}

void Application::RenderGame(float deltaTime)
{
    (void)deltaTime;
    if (!m_Editor) return;

    m_GameViewport->BindFramebuffer();
    {
        glEnable(GL_DEPTH_TEST);

        // ── Câmera primária da cena ───────────────────────────────────────────
        SceneEntity* camEntity = m_Editor->GetPrimaryCamera();
        if (!camEntity || !camEntity->Camera) {
            // Sem câmera: sky vazio para indicar que falta câmera na cena
            glm::mat4 identView = glm::mat4(1.0f);
            glm::mat4 identProj = glm::perspective(
                glm::radians(60.0f),
                m_GameViewport->GetSize().x / std::max(m_GameViewport->GetSize().y, 1.0f),
                0.1f, 1000.0f);
            m_SkyRenderer->Draw(identView, identProj);
        } else {
            // Monta view matrix a partir do transform da entidade câmera
            const auto& t   = camEntity->Transform;
            const auto& cam = *camEntity->Camera;

            glm::mat4 rotMat = glm::mat4(1.0f);
            rotMat = glm::rotate(rotMat, glm::radians(t.Rotation.x), {1,0,0});
            rotMat = glm::rotate(rotMat, glm::radians(t.Rotation.y), {0,1,0});
            rotMat = glm::rotate(rotMat, glm::radians(t.Rotation.z), {0,0,1});

            glm::vec3 forward = glm::normalize(glm::vec3(rotMat * glm::vec4(0,0,-1,0)));
            glm::vec3 up      = glm::normalize(glm::vec3(rotMat * glm::vec4(0,1, 0,0)));

            glm::mat4 view = glm::lookAt(t.Position, t.Position + forward, up);
            float aspect = m_GameViewport->GetSize().x / std::max(m_GameViewport->GetSize().y, 1.0f);
            glm::mat4 proj = cam.GetProjection(aspect);

            m_SkyRenderer->Draw(view, proj);

            m_SceneRenderer->RenderEntities(
                m_Editor->GetEntities(), view, proj, t.Position);
        }
    }
    m_GameViewport->UnbindFramebuffer();
}

void Application::RenderImGui(float deltaTime)
{
    if (!m_Editor) {
        ProjectInfo chosen;
        if (m_ProjectManager->Draw(chosen))
            OpenProject(chosen);
        return;
    }

    m_Editor->Render(
        m_SceneViewport.get(),
        m_GameViewport.get(),
        deltaTime
    );

    // File > Project Manager: o editor já confirmou o que havia para salvar.
    // Destruir aqui é seguro: o frame do ImGui já tem tudo que o editor desenhou.
    if (m_Editor->ConsumeCloseProjectRequest())
        CloseProject();
}

void Application::Shutdown()
{
    if (m_ScriptEngine) m_ScriptEngine->SetLogCallback(nullptr);
    m_AudioEngine.reset();
    m_ScriptEngine.reset();
    m_SkyRenderer.reset();
    m_SceneRenderer.reset();
    m_Editor.reset();
    m_ProjectManager.reset();
    m_GameViewport.reset();
    m_SceneViewport.reset();

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();

    m_InputManager.reset();
    m_Window.reset();
    glfwTerminate();
}