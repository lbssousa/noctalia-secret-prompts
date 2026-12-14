--!nonstrict
-- Paths and validation shared by the service and the panel.

local M = {}

M.PANEL = "lbssousa/secret-prompts:prompt"

-- 16 random bytes in hex, made by the client; anything else is refused, so a request can never
-- point the plugin at another path.
function M.validId(id)
  return type(id) == "string" and #id == 32 and string.match(id, "^[0-9a-f]+$") ~= nil
end

function M.promptDir(id)
  local runtime = noctalia.getenv("XDG_RUNTIME_DIR")
  if runtime == nil or runtime == "" or not M.validId(id) then
    return nil
  end
  return runtime .. "/noctalia-secret-prompts/" .. id
end

-- "ok\n<value>", "ok save\n<value>", "notok" or "cancel"; read and removed by the client. With
-- `save` the client also saves the value in the keyring; only for requests that offer it.
function M.reply(id, result, value, save)
  local dir = M.promptDir(id)
  if dir == nil then
    return false
  end
  local content = result
  if result == "ok" then
    content = (if save then "ok save\n" else "ok\n") .. (value or "")
  end
  local ok = noctalia.writeFile(dir .. "/reply", content)
  return ok == true
end

-- OpenSSH's security key (FIDO) prompts, to be shown in the user's language. The ssh client
-- reads a key's flags and asks "Enter PIN for <type> key <fp>" before signing, then shows
-- "Confirm user presence for key <type> <fp>" while the key blinks. ssh-agent tries to sign
-- first and, when the key wants the PIN, asks "Enter PIN and confirm user presence for <type>
-- key <fp>" instead, with nothing on screen once the PIN is in: the description has to say that
-- a touch comes next. The notice may carry more lines (the agent appends where the signature
-- goes); they are kept as they are.
local SK_PROMPTS = {
  { key = "sk-pin-touch", pattern = "^Enter PIN and confirm user presence for (%S+) key (%S-):?$" },
  { key = "sk-pin", pattern = "^Enter PIN for (%S+) key (%S-):?$" },
  { key = "sk-touch", pattern = "^Confirm user presence for key (%S+) (%S-):?$" },
}

-- The translation key, its substitutions and the lines after the first, or nil for any other
-- prompt.
function M.securityKeyPrompt(text)
  if type(text) ~= "string" then
    return nil
  end
  local first, rest = string.match(text, "^([^\n]*)\n?(.*)$")
  for _, prompt in SK_PROMPTS do
    local keyType, fingerprint = string.match(first, prompt.pattern)
    if keyType ~= nil then
      return prompt.key, { type = keyType, fingerprint = fingerprint }, rest
    end
  end
  return nil
end

return M
