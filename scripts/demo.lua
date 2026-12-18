-- Virtual-key codes are used so the script needs no Windows headers.
local KEYS = { W = 87, A = 65, S = 83, D = 68, SPACE = 32 }
local position = { x = 0.0, y = 1.0, z = 0.0 }

local function clamp(value, minimum, maximum)
    return math.max(minimum, math.min(maximum, value))
end

function on_start()
    local x, y, z = get_position("demo")
    if x ~= nil then
        position.x, position.y, position.z = x, y, z
    end
    -- An empty name selects the first glTF animation. Procedural models simply
    -- return false and keep their scripted rotation.
    play_anim("demo", "")
end

function on_update(dt)
    local moveX, moveZ = 0.0, 0.0
    if is_key_down(KEYS.W) then moveZ = moveZ + 1.0 end
    if is_key_down(KEYS.S) then moveZ = moveZ - 1.0 end
    if is_key_down(KEYS.A) then moveX = moveX - 1.0 end
    if is_key_down(KEYS.D) then moveX = moveX + 1.0 end

    local length = math.sqrt(moveX * moveX + moveZ * moveZ)
    if length > 0.0 then
        local speed = 2.4 * dt / length
        position.x = clamp(position.x + moveX * speed, -4.5, 4.5)
        position.z = clamp(position.z + moveZ * speed, -4.5, 4.5)
    end
    set_position("demo", position.x, position.y, position.z)

    local yaw = 35.0 * dt
    if is_mouse_down(0) then
        local mouseX, mouseY = get_mouse_delta()
        yaw = yaw + mouseX * 0.35
        rotate("demo", 1.0, 0.0, 0.0, mouseY * 0.20)
    end
    rotate("demo", 0.0, 1.0, 0.0, yaw)

    if was_key_pressed(KEYS.SPACE) then
        play_sound("space", position.x, position.y, position.z)
    end
end
