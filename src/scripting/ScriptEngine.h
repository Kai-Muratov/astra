#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>

struct lua_State;

namespace astra {

class AudioSystem;
class Input;
class SceneObject;

class ScriptEngine {
public:
    ScriptEngine() = default;
    ~ScriptEngine();

    bool Initialize();
    void Shutdown();
    bool Reset();
    void ClearObjects() { m_objects.clear(); }
    bool LoadFile(const std::filesystem::path& path);
    void OnStart();
    void OnUpdate(float deltaTime);

    void RegisterObject(const std::string& name, const std::weak_ptr<SceneObject>& object);
    void SetInput(Input* input) { m_input = input; }
    void SetInputEnabled(bool keyboardEnabled, bool mouseEnabled);
    void SetAudio(AudioSystem* audio) { m_audio = audio; }

private:
    static int LuaSetPosition(lua_State* state);
    static int LuaRotate(lua_State* state);
    static int LuaPlayAnimation(lua_State* state);
    static int LuaHasAnimation(lua_State* state);
    static int LuaPlaySound(lua_State* state);
    static int LuaIsKeyDown(lua_State* state);
    static int LuaWasKeyPressed(lua_State* state);
    static int LuaIsMouseDown(lua_State* state);
    static int LuaGetMouseDelta(lua_State* state);
    static int LuaGetPosition(lua_State* state);

    void RegisterFunctions();
    std::shared_ptr<SceneObject> FindObject(const char* name) const;
    bool ReportError(const char* context);

    lua_State* m_lua = nullptr;
    Input* m_input = nullptr;
    AudioSystem* m_audio = nullptr;
    std::unordered_map<std::string, std::weak_ptr<SceneObject>> m_objects;
    bool m_keyboardInputEnabled = true;
    bool m_mouseInputEnabled = true;
    bool m_failed = false;
};

} // namespace astra
