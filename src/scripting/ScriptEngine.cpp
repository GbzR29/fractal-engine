#include "LuaScriptEngine.hpp"
#include "SceneEntity.hpp"
#include "AssetLoader.hpp"
#include "InputManager.hpp"

#ifdef FE_ENABLE_LUA
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}
#endif

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <sstream>
#include <unordered_map>

// ─────────────────────────────────────────────────────────────────────────────
//  Helpers internos
// ─────────────────────────────────────────────────────────────────────────────
#ifdef FE_ENABLE_LUA
static lua_State* L(void* p) { return static_cast<lua_State*>(p); }

static LuaScriptEngine* EngineFromUpvalue(lua_State* state)
{
    return static_cast<LuaScriptEngine*>(lua_touserdata(state, lua_upvalueindex(1)));
}

// print() → console do editor. luaL_tolstring respeita __tostring e formata
// números/booleanos/tabelas, ao contrário de lua_tostring.
static int lua_print(lua_State* state)
{
    std::string line;
    int n = lua_gettop(state);
    for (int i = 1; i <= n; i++) {
        if (i > 1) line += "\t";
        size_t len = 0;
        const char* s = luaL_tolstring(state, i, &len);
        line.append(s, len);
        lua_pop(state, 1);
    }
    EngineFromUpvalue(state)->Print(line);
    return 0;
}

// Chave do registry para o ambiente de uma entidade (usando o ID como chave)
static void entity_env_key(lua_State* state, uint32_t id)
{
    lua_pushliteral(state, "FE_entity_env_");
    lua_pushinteger(state, (lua_Integer)id);
    lua_concat(state, 2);
}

// ── input.* ──────────────────────────────────────────────────────────────────

// Aceita "W", "w", "7", "Space", "Left", "Shift"... Devolve -1 se desconhecido.
static int KeyFromName(const char* name)
{
    std::string k(name);
    std::transform(k.begin(), k.end(), k.begin(),
                   [](unsigned char c) { return (char)std::toupper(c); });

    // GLFW usa ASCII maiúsculo para letras e dígitos
    if (k.size() == 1 && std::isalnum((unsigned char)k[0]))
        return k[0];

    static const std::unordered_map<std::string, int> named = {
        { "SPACE",     GLFW_KEY_SPACE         }, { "ENTER",  GLFW_KEY_ENTER      },
        { "ESCAPE",    GLFW_KEY_ESCAPE        }, { "TAB",    GLFW_KEY_TAB        },
        { "BACKSPACE", GLFW_KEY_BACKSPACE     },
        { "LEFT",      GLFW_KEY_LEFT          }, { "RIGHT",  GLFW_KEY_RIGHT      },
        { "UP",        GLFW_KEY_UP            }, { "DOWN",   GLFW_KEY_DOWN       },
        { "SHIFT",     GLFW_KEY_LEFT_SHIFT    }, { "RSHIFT", GLFW_KEY_RIGHT_SHIFT },
        { "CTRL",      GLFW_KEY_LEFT_CONTROL  }, { "RCTRL",  GLFW_KEY_RIGHT_CONTROL },
        { "ALT",       GLFW_KEY_LEFT_ALT      },
        { "F1", GLFW_KEY_F1 }, { "F2", GLFW_KEY_F2 }, { "F3", GLFW_KEY_F3 },
        { "F4", GLFW_KEY_F4 }, { "F5", GLFW_KEY_F5 }, { "F6", GLFW_KEY_F6 },
    };
    auto it = named.find(k);
    return it != named.end() ? it->second : -1;
}

template <bool (InputManager::*Query)(KeyCode) const>
static int lua_key_query(lua_State* state)
{
    const char* name = luaL_checkstring(state, 1);
    LuaScriptEngine* engine = EngineFromUpvalue(state);
    InputManager* in = engine->GetInputManager();
    int key = KeyFromName(name);
    if (key < 0) return luaL_error(state, "tecla desconhecida: '%s'", name);
    lua_pushboolean(state, in && !engine->IsKeyboardBlocked() && (in->*Query)(key));
    return 1;
}

static int lua_mouse_down(lua_State* state)
{
    int btn = (int)luaL_optinteger(state, 1, 0);
    InputManager* in = EngineFromUpvalue(state)->GetInputManager();
    lua_pushboolean(state, in && in->IsMouseButtonDown(btn));
    return 1;
}

static int lua_mouse_delta(lua_State* state)
{
    InputManager* in = EngineFromUpvalue(state)->GetInputManager();
    glm::vec2 d = in ? in->GetMouseDelta() : glm::vec2(0.0f);
    lua_pushnumber(state, d.x);
    lua_pushnumber(state, d.y);
    return 2;
}

static int lua_scroll(lua_State* state)
{
    InputManager* in = EngineFromUpvalue(state)->GetInputManager();
    lua_pushnumber(state, in ? in->GetScrollDelta() : 0.0f);
    return 1;
}
#endif

// ─────────────────────────────────────────────────────────────────────────────
LuaScriptEngine::LuaScriptEngine()  = default;
LuaScriptEngine::~LuaScriptEngine() { Shutdown(); }

void LuaScriptEngine::Print(const std::string& message, bool isError)
{
    if (m_Log) m_Log(isError, message);
    else       (isError ? std::cerr : std::cout) << "[Lua] " << message << "\n";
}

bool LuaScriptEngine::Init()
{
#ifdef FE_ENABLE_LUA
    if (m_L) return true;

    lua_State* state = luaL_newstate();
    if (!state) { m_LastError = "luaL_newstate falhou"; return false; }
    luaL_openlibs(state);
    m_L = state;

    lua_pushlightuserdata(state, this);
    lua_pushcclosure(state, lua_print, 1);
    lua_setglobal(state, "print");

    RegisterInputApi();

    std::cout << "[Lua] Script engine iniciado (Lua " LUA_VERSION_MAJOR "." LUA_VERSION_MINOR ")\n";
    return true;
#else
    m_LastError = "Lua não compilado (FE_ENABLE_LUA=OFF)";
    return false;
#endif
}

void LuaScriptEngine::RegisterInputApi()
{
#ifdef FE_ENABLE_LUA
    lua_State* state = L(m_L);

    const luaL_Reg funcs[] = {
        { "down",        lua_key_query<&InputManager::IsKeyDown>     },
        { "pressed",     lua_key_query<&InputManager::IsKeyPressed>  },
        { "released",    lua_key_query<&InputManager::IsKeyReleased> },
        { "mouse_down",  lua_mouse_down  },
        { "mouse_delta", lua_mouse_delta },
        { "scroll",      lua_scroll      },
        { nullptr,       nullptr         },
    };

    lua_newtable(state);
    lua_pushlightuserdata(state, this);
    luaL_setfuncs(state, funcs, 1);   // cada função recebe `this` como upvalue
    lua_setglobal(state, "input");
#endif
}

void LuaScriptEngine::Shutdown()
{
#ifdef FE_ENABLE_LUA
    if (m_L) {
        lua_close(L(m_L));
        m_L = nullptr;
    }
    m_Running = false;
#endif
}

bool LuaScriptEngine::Execute(const std::string& code)
{
#ifdef FE_ENABLE_LUA
    if (!m_L) return false;
    lua_State* state = L(m_L);
    const int top = lua_gettop(state);

    // Tenta primeiro como expressão para ecoar o resultado ("1+1" → 2)
    const std::string asExpr = "return " + code;
    int status = luaL_loadbuffer(state, asExpr.c_str(), asExpr.size(), "=console");
    if (status != LUA_OK) {
        lua_pop(state, 1);
        status = luaL_loadbuffer(state, code.c_str(), code.size(), "=console");
    }
    if (status == LUA_OK)
        status = lua_pcall(state, 0, LUA_MULTRET, 0);

    if (status != LUA_OK) {
        const char* msg = lua_tostring(state, -1);
        Print(msg ? msg : "erro desconhecido", true);
        lua_settop(state, top);
        return false;
    }

    const int nResults = lua_gettop(state) - top;
    if (nResults > 0) {
        std::string line;
        for (int i = top + 1; i <= top + nResults; i++) {
            if (i > top + 1) line += "\t";
            size_t len = 0;
            const char* s = luaL_tolstring(state, i, &len);
            line.append(s, len);
            lua_pop(state, 1);
        }
        Print(line);
    }
    lua_settop(state, top);
    return true;
#else
    (void)code;
    return false;
#endif
}

// ─────────────────────────────────────────────────────────────────────────────
//  Carregar script de uma entidade
// ─────────────────────────────────────────────────────────────────────────────
bool LuaScriptEngine::ReloadScript(SceneEntity& e)
{
    if (!e.HasScript()) return false;
#ifdef FE_ENABLE_LUA
    if (!m_L) { m_LastError = "Engine não inicializado"; return false; }

    auto& sc   = *e.Script;
    sc.loaded  = false;
    sc.lastError.clear();

    std::filesystem::path absPath = AssetLoader::resolve(sc.scriptPath);
    if (sc.scriptPath.empty() || !std::filesystem::exists(absPath)) {
        sc.lastError = "Arquivo não encontrado: " + AssetLoader::displayName(absPath);
        m_LastError  = sc.lastError;
        return false;
    }

    lua_State* state = L(m_L);

    // Ambiente isolado por entidade; herda de _G via __index para ver a stdlib
    lua_newtable(state);                          // env
    lua_newtable(state);                          // meta
    lua_getglobal(state, "_G");
    lua_setfield(state, -2, "__index");           // meta.__index = _G
    lua_setmetatable(state, -2);                  // setmetatable(env, meta)

    entity_env_key(state, e.ID);
    lua_pushvalue(state, -2);
    lua_settable(state, LUA_REGISTRYINDEX);       // registry[key] = env
    lua_pop(state, 1);

    // Lê o arquivo aqui em vez de luaL_loadfile: fopen não abre caminhos com
    // caracteres fora do code page no Windows, e o chunk name curto
    // ("@scripts/x.lua") deixa as mensagens de erro legíveis e casáveis pelo editor.
    std::string source;
    {
        std::ifstream in(absPath, std::ios::binary);
        if (!in.is_open()) {
            sc.lastError = "Não foi possível ler: " + AssetLoader::displayName(absPath);
            m_LastError  = sc.lastError;
            return false;
        }
        std::ostringstream ss;
        ss << in.rdbuf();
        source = ss.str();
    }
    const std::string chunkName = "@" + AssetLoader::displayName(absPath);

    int status = luaL_loadbufferx(state, source.data(), source.size(), chunkName.c_str(), "t");
    if (status != LUA_OK) {
        sc.lastError = lua_tostring(state, -1);
        m_LastError  = sc.lastError;
        lua_pop(state, 1);
        return false;
    }

    entity_env_key(state, e.ID);
    lua_gettable(state, LUA_REGISTRYINDEX);
    lua_setupvalue(state, -2, 1);                 // chunk._ENV = env

    // Executa o chunk (define OnStart/OnUpdate/etc. dentro de env)
    status = lua_pcall(state, 0, 0, 0);
    if (status != LUA_OK) {
        sc.lastError = lua_tostring(state, -1);
        m_LastError  = sc.lastError;
        lua_pop(state, 1);
        return false;
    }

    sc.loaded = true;
    return true;
#else
    e.Script->lastError = "Lua não disponível";
    return false;
#endif
}

// ─────────────────────────────────────────────────────────────────────────────
//  Sincronização C++ ↔ Lua
// ─────────────────────────────────────────────────────────────────────────────
#ifdef FE_ENABLE_LUA

// Deixa no topo da pilha a sub-tabela t[field], criando-a se não existir.
// Reusar a tabela mantém válidas referências guardadas pelo script (local p = self.position).
static void GetOrCreateTable(lua_State* state, int parentIdx, const char* field)
{
    lua_getfield(state, parentIdx, field);
    if (lua_istable(state, -1)) return;
    lua_pop(state, 1);
    lua_newtable(state);
    lua_pushvalue(state, -1);
    lua_setfield(state, parentIdx, field);
}

void LuaScriptEngine::SyncToLua(SceneEntity& e)
{
    lua_State* state = L(m_L);

    entity_env_key(state, e.ID);
    lua_gettable(state, LUA_REGISTRYINDEX);
    if (!lua_istable(state, -1)) { lua_pop(state, 1); return; }
    int envIdx = lua_gettop(state);

    // self é reaproveitado entre frames: campos criados pelo script sobrevivem
    GetOrCreateTable(state, envIdx, "self");
    int selfIdx = lua_gettop(state);

    lua_pushstring(state, e.Tag.Name.c_str());
    lua_setfield(state, selfIdx, "name");

    lua_pushboolean(state, e.Active ? 1 : 0);
    lua_setfield(state, selfIdx, "active");

    auto writeVec3 = [&](const char* field, const glm::vec3& v) {
        GetOrCreateTable(state, selfIdx, field);
        lua_pushnumber(state, v.x); lua_setfield(state, -2, "x");
        lua_pushnumber(state, v.y); lua_setfield(state, -2, "y");
        lua_pushnumber(state, v.z); lua_setfield(state, -2, "z");
        lua_pop(state, 1);
    };

    writeVec3("position", e.Transform.Position);
    writeVec3("rotation", e.Transform.Rotation);
    writeVec3("scale",    e.Transform.Scale);

    lua_pop(state, 2); // self + env
}

void LuaScriptEngine::SyncFromLua(SceneEntity& e)
{
    lua_State* state = L(m_L);

    entity_env_key(state, e.ID);
    lua_gettable(state, LUA_REGISTRYINDEX);
    if (!lua_istable(state, -1)) { lua_pop(state, 1); return; }

    lua_getfield(state, -1, "self");
    if (!lua_istable(state, -1)) { lua_pop(state, 2); return; }
    int selfIdx = lua_gettop(state);

    lua_getfield(state, selfIdx, "active");
    if (lua_isboolean(state, -1)) e.Active = (lua_toboolean(state, -1) != 0);
    lua_pop(state, 1);

    // Campos não numéricos (ex.: script atribuiu nil) mantêm o valor atual
    auto readVec3 = [&](const char* field, glm::vec3& out) {
        lua_getfield(state, selfIdx, field);
        if (lua_istable(state, -1)) {
            const char* axes[3] = { "x", "y", "z" };
            for (int i = 0; i < 3; i++) {
                lua_getfield(state, -1, axes[i]);
                if (lua_isnumber(state, -1)) out[i] = (float)lua_tonumber(state, -1);
                lua_pop(state, 1);
            }
        }
        lua_pop(state, 1);
    };

    readVec3("position", e.Transform.Position);
    readVec3("rotation", e.Transform.Rotation);
    readVec3("scale",    e.Transform.Scale);

    lua_pop(state, 2); // self + env
}

bool LuaScriptEngine::CallEntityFunc(SceneEntity& e, const char* funcName, std::optional<float> arg)
{
    lua_State* state = L(m_L);

    entity_env_key(state, e.ID);
    lua_gettable(state, LUA_REGISTRYINDEX);
    if (!lua_istable(state, -1)) { lua_pop(state, 1); return true; }

    lua_getfield(state, -1, funcName);
    if (!lua_isfunction(state, -1)) {
        lua_pop(state, 2); // valor + env
        return true;       // função opcional
    }

    int nArgs = 0;
    if (arg) {
        lua_pushnumber(state, (lua_Number)*arg);
        nArgs = 1;
    }

    int status = lua_pcall(state, nArgs, 0, 0);
    if (status == LUA_OK) {
        lua_pop(state, 1); // env
        return true;
    }

    // Pilha: env, mensagem de erro
    const char* msg = lua_tostring(state, -1);
    std::string err = msg ? msg : "erro sem mensagem";
    lua_pop(state, 2);

    m_LastError = err;
    if (e.HasScript()) {
        e.Script->lastError = err;
        // Desliga o script até o próximo Play para não repetir o erro a cada frame
        e.Script->loaded = false;
    }
    Print(e.Tag.Name + " :: " + funcName + ": " + err, true);
    return false;
}
#endif

// ─────────────────────────────────────────────────────────────────────────────
//  Lifecycle
// ─────────────────────────────────────────────────────────────────────────────
void LuaScriptEngine::OnStart(std::vector<std::unique_ptr<SceneEntity>>& entities)
{
#ifdef FE_ENABLE_LUA
    if (!m_L) return;
    m_Running = true;
    for (auto& e : entities) {
        if (!e->HasScript()) continue;
        // Recarrega sempre: cada Play começa com o estado do script zerado e
        // pega edições feitas no arquivo desde o último Play.
        if (!ReloadScript(*e)) {
            Print(e->Tag.Name + ": " + e->Script->lastError, true);
            continue;
        }
        SyncToLua(*e);
        if (CallEntityFunc(*e, "OnStart"))
            SyncFromLua(*e);
    }
#else
    (void)entities;
#endif
}

void LuaScriptEngine::OnUpdate(std::vector<std::unique_ptr<SceneEntity>>& entities, float dt)
{
#ifdef FE_ENABLE_LUA
    if (!m_L || !m_Running) return;
    for (auto& e : entities) {
        if (!e->HasScript() || !e->Script->loaded || !e->Active) continue;
        SyncToLua(*e);
        if (CallEntityFunc(*e, "OnUpdate", dt))
            SyncFromLua(*e);
    }
#else
    (void)entities; (void)dt;
#endif
}

void LuaScriptEngine::OnStop(std::vector<std::unique_ptr<SceneEntity>>& entities)
{
#ifdef FE_ENABLE_LUA
    if (!m_L) return;
    m_Running = false;
    for (auto& e : entities) {
        if (!e->HasScript() || !e->Script->loaded) continue;
        SyncToLua(*e);
        CallEntityFunc(*e, "OnDestroy");
    }
#else
    (void)entities;
#endif
}
