-- Movimento WASD + pulo. Anexe a um Cube e aperte Play.
-- Campos em self (self.velY) persistem entre frames.

local speed   = 5.0
local jumpVel = 6.0
local gravity = -18.0

function OnStart()
    self.velY = 0.0
    print("player_move em " .. self.name .. " — WASD para andar, Space para pular")
end

function OnUpdate(dt)
    local dx, dz = 0.0, 0.0
    if input.down("W") then dz = dz - 1 end
    if input.down("S") then dz = dz + 1 end
    if input.down("A") then dx = dx - 1 end
    if input.down("D") then dx = dx + 1 end

    local len = math.sqrt(dx * dx + dz * dz)
    if len > 0 then
        local boost = input.down("Shift") and 2.0 or 1.0
        self.position.x = self.position.x + dx / len * speed * boost * dt
        self.position.z = self.position.z + dz / len * speed * boost * dt
    end

    local grounded = self.position.y <= 0.5
    if grounded and input.pressed("Space") then
        self.velY = jumpVel
    end

    self.velY = self.velY + gravity * dt
    self.position.y = self.position.y + self.velY * dt
    if self.position.y < 0.5 then
        self.position.y = 0.5
        self.velY = 0.0
    end
end
