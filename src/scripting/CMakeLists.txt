# src/scripting/CMakeLists.txt

# Sempre compilado: com FE_ENABLE_LUA=OFF o arquivo vira stubs (#ifdef interno),
# e o Application continua linkando LuaScriptEngine.
target_sources(FractalEngineLib PRIVATE ScriptEngine.cpp)
