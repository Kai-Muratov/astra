#include "scripting/ScriptEngine.h"

#include <cmath>

#include "audio/AudioSystem.h"
#include "core/Input.h"
#include "core/Log.h"
#include "scene/Scene.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

namespace astra {
namespace {

ScriptEngine* Self(lua_State* state) {
    return static_cast<ScriptEngine*>(lua_touserdata(state, lua_upvalueindex(1)));
}

Vec3 CheckVec3(lua_State* state, int firstArgument) {
    return {
        static_cast<float>(luaL_checknumber(state, firstArgument)),
        static_cast<float>(luaL_checknumber(state, firstArgument + 1)),
        static_cast<float>(luaL_checknumber(state, firstArgument + 2))
    };
}

} // namespace

ScriptEngine::~ScriptEngine() {
    Shutdown();
}

bool ScriptEngine::Initialize() {
    if (m_lua) return true;
    m_lua = luaL_newstate();
    if (!m_lua) {
        Log::Error("Could not create Lua state");
        return false;
    }

    // Demo scripts are trusted, but OS and filesystem libraries are unnecessary.
    const luaL_Reg libraries[] = {
        {"_G", luaopen_base},
        {LUA_MATHLIBNAME, luaopen_math},
        {LUA_STRLIBNAME, luaopen_string},
        {LUA_TABLIBNAME, luaopen_table},
        {nullptr, nullptr}
    };
    for (const luaL_Reg* library = libraries; library->func; ++library) {
        luaL_requiref(m_lua, library->name, library->func, 1);
        lua_pop(m_lua, 1);
    }
    RegisterFunctions();
    m_failed = false;
    return true;
}

void ScriptEngine::Shutdown() {
    if (m_lua) {
        lua_close(m_lua);
        m_lua = nullptr;
    }
    m_objects.clear();
}

void ScriptEngine::SetInputEnabled(bool keyboardEnabled, bool mouseEnabled) {
    if (m_input && m_keyboardInputEnabled != keyboardEnabled) {
        // Clear stale held keys on both edges, but retain a press latched in
        // the current frame when entering the viewport.
        m_input->ResetKeyboard(keyboardEnabled);
    }
    if (m_input && m_mouseInputEnabled != mouseEnabled) {
        // Viewport mouse ownership already rejects buttons dragged from UI;
        // preserve a fresh Scene click so the first drag is not swallowed.
        m_input->ResetMouse(mouseEnabled);
    }
    m_keyboardInputEnabled = keyboardEnabled;
    m_mouseInputEnabled = mouseEnabled;
}

void ScriptEngine::RegisterFunctions() {
    struct Binding { const char* Name; lua_CFunction Function; };
    const Binding bindings[] = {
        {"set_position", &ScriptEngine::LuaSetPosition},
        {"rotate", &ScriptEngine::LuaRotate},
        {"play_anim", &ScriptEngine::LuaPlayAnimation},
        {"has_anim", &ScriptEngine::LuaHasAnimation},
        {"play_sound", &ScriptEngine::LuaPlaySound},
        {"is_key_down", &ScriptEngine::LuaIsKeyDown},
        {"was_key_pressed", &ScriptEngine::LuaWasKeyPressed},
        {"is_mouse_down", &ScriptEngine::LuaIsMouseDown},
        {"get_mouse_delta", &ScriptEngine::LuaGetMouseDelta},
        {"get_position", &ScriptEngine::LuaGetPosition},
    };
    for (const Binding& binding : bindings) {
        lua_pushlightuserdata(m_lua, this);
        lua_pushcclosure(m_lua, binding.Function, 1);
        lua_setglobal(m_lua, binding.Name);
    }
}

bool ScriptEngine::LoadFile(const std::filesystem::path& path) {
    if (!m_lua) return false;
    m_failed = false;
    const std::string nativePath = path.string();
    if (luaL_loadfilex(m_lua, nativePath.c_str(), nullptr) != LUA_OK) {
        return ReportError("loading script");
    }
    if (lua_pcall(m_lua, 0, 0, 0) != LUA_OK) {
        return ReportError("running script chunk");
    }
    Log::Info("Loaded Lua script: " + path.string());
    return true;
}

void ScriptEngine::OnStart() {
    if (!m_lua || m_failed) return;
    lua_getglobal(m_lua, "on_start");
    if (lua_isnil(m_lua, -1)) {
        lua_pop(m_lua, 1);
        return;
    }
    if (lua_pcall(m_lua, 0, 0, 0) != LUA_OK) {
        ReportError("on_start");
    }
}

void ScriptEngine::OnUpdate(float deltaTime) {
    if (!m_lua || m_failed) return;
    lua_getglobal(m_lua, "on_update");
    if (lua_isnil(m_lua, -1)) {
        lua_pop(m_lua, 1);
        return;
    }
    lua_pushnumber(m_lua, deltaTime);
    if (lua_pcall(m_lua, 1, 0, 0) != LUA_OK) {
        ReportError("on_update");
    }
}

bool ScriptEngine::ReportError(const char* context) {
    const char* message = m_lua ? lua_tostring(m_lua, -1) : "unknown Lua error";
    Log::Error("Lua error while " + std::string(context) + ": " + (message ? message : "unknown"));
    if (m_lua) lua_pop(m_lua, 1);
    m_failed = true;
    return false;
}

void ScriptEngine::RegisterObject(const std::string& name, const std::weak_ptr<SceneObject>& object) {
    m_objects[name] = object;
}

std::shared_ptr<SceneObject> ScriptEngine::FindObject(const char* name) const {
    const auto found = m_objects.find(name ? name : "");
    return found != m_objects.end() ? found->second.lock() : nullptr;
}

int ScriptEngine::LuaSetPosition(lua_State* state) {
    ScriptEngine* self = Self(state);
    const char* name = luaL_checkstring(state, 1);
    const Vec3 position = CheckVec3(state, 2);
    auto object = self->FindObject(name);
    if (object) object->SetPosition(position);
    lua_pushboolean(state, object ? 1 : 0);
    return 1;
}

int ScriptEngine::LuaRotate(lua_State* state) {
    ScriptEngine* self = Self(state);
    const char* name = luaL_checkstring(state, 1);
    const Vec3 axis = CheckVec3(state, 2);
    const float degrees = static_cast<float>(luaL_checknumber(state, 5));
    auto object = self->FindObject(name);
    if (object) object->Rotate(axis, degrees);
    lua_pushboolean(state, object ? 1 : 0);
    return 1;
}

int ScriptEngine::LuaPlayAnimation(lua_State* state) {
    ScriptEngine* self = Self(state);
    const char* name = luaL_checkstring(state, 1);
    const char* animation = luaL_optstring(state, 2, "");
    auto object = self->FindObject(name);
    const bool result = object && object->PlayAnimation(animation);
    lua_pushboolean(state, result ? 1 : 0);
    return 1;
}

int ScriptEngine::LuaHasAnimation(lua_State* state) {
    ScriptEngine* self = Self(state);
    const char* name = luaL_checkstring(state, 1);
    const char* animation = luaL_optstring(state, 2, "");
    auto object = self->FindObject(name);
    const bool result = object && object->HasAnimation(animation);
    lua_pushboolean(state, result ? 1 : 0);
    return 1;
}

int ScriptEngine::LuaPlaySound(lua_State* state) {
    ScriptEngine* self = Self(state);
    const char* name = luaL_checkstring(state, 1);
    bool result = false;
    if (self->m_audio) {
        if (lua_gettop(state) >= 4) {
            const Vec3 position = CheckVec3(state, 2);
            result = self->m_audio->PlaySound(name, position);
        } else {
            result = self->m_audio->PlaySound(name);
        }
    }
    lua_pushboolean(state, result ? 1 : 0);
    return 1;
}

int ScriptEngine::LuaIsKeyDown(lua_State* state) {
    ScriptEngine* self = Self(state);
    const auto key = static_cast<std::uint32_t>(luaL_checkinteger(state, 1));
    lua_pushboolean(state, self->m_keyboardInputEnabled && self->m_input && self->m_input->IsKeyDown(key) ? 1 : 0);
    return 1;
}

int ScriptEngine::LuaWasKeyPressed(lua_State* state) {
    ScriptEngine* self = Self(state);
    const auto key = static_cast<std::uint32_t>(luaL_checkinteger(state, 1));
    lua_pushboolean(state, self->m_keyboardInputEnabled && self->m_input && self->m_input->WasKeyPressed(key) ? 1 : 0);
    return 1;
}

int ScriptEngine::LuaIsMouseDown(lua_State* state) {
    ScriptEngine* self = Self(state);
    const auto button = static_cast<std::uint32_t>(luaL_checkinteger(state, 1));
    lua_pushboolean(state, self->m_mouseInputEnabled && self->m_input && self->m_input->IsMouseDown(button) ? 1 : 0);
    return 1;
}

int ScriptEngine::LuaGetMouseDelta(lua_State* state) {
    ScriptEngine* self = Self(state);
    const Vec2 delta = self->m_mouseInputEnabled && self->m_input ? self->m_input->MouseDelta() : Vec2{};
    lua_pushnumber(state, delta.x);
    lua_pushnumber(state, delta.y);
    return 2;
}

int ScriptEngine::LuaGetPosition(lua_State* state) {
    ScriptEngine* self = Self(state);
    const char* name = luaL_checkstring(state, 1);
    auto object = self->FindObject(name);
    if (!object) {
        lua_pushnil(state);
        return 1;
    }
    const Vec3& position = object->GetPosition();
    lua_pushnumber(state, position.x);
    lua_pushnumber(state, position.y);
    lua_pushnumber(state, position.z);
    return 3;
}

} // namespace astra
