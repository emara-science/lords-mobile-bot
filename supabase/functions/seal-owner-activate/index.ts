import "jsr:@supabase/functions-js/edge-runtime.d.ts";

const json = (body: unknown, status = 200) =>
  new Response(JSON.stringify(body), {
    status,
    headers: { "content-type": "application/json; charset=utf-8", "cache-control": "no-store" },
  });

function equalConstantTime(a: string, b: string): boolean {
  if (a.length !== b.length) return false;
  let diff = 0;
  for (let i = 0; i < a.length; i++) diff |= a.charCodeAt(i) ^ b.charCodeAt(i);
  return diff === 0;
}

async function sha256(value: string): Promise<string> {
  const digest = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(value));
  return [...new Uint8Array(digest)].map((b) => b.toString(16).padStart(2, "0")).join("");
}

Deno.serve(async (req: Request) => {
  if (req.method !== "POST") return json({ error: "method_not_allowed" }, 405);

  const botToken = Deno.env.get("SEAL_BOT_TOKEN");
  const url = Deno.env.get("SUPABASE_URL");
  const serviceKey = Deno.env.get("SUPABASE_SERVICE_ROLE_KEY");
  if (!botToken || !url || !serviceKey) return json({ error: "server_not_configured" }, 503);

  const suppliedToken = req.headers.get("x-seal-bot-token") ?? "";
  if (!equalConstantTime(suppliedToken, botToken)) return json({ error: "unauthorized" }, 401);

  let body: { sender_name?: unknown; activation_code?: unknown };
  try { body = await req.json(); } catch { return json({ error: "invalid_json" }, 400); }

  const sender = typeof body.sender_name === "string" ? body.sender_name.trim() : "";
  const code = typeof body.activation_code === "string" ? body.activation_code.trim() : "";
  const codeBody = code.startsWith("//-") && code.endsWith("-//") ? code.slice(3, -3) : "";
  if (!sender || sender.length > 32 || !/^[0-9]{1,64}$/.test(codeBody)) {
    return json({ error: "invalid_activation_format" }, 400);
  }

  const headers = {
    apikey: serviceKey,
    authorization: `Bearer ${serviceKey}`,
    "content-type": "application/json",
  };
  const base = `${url}/rest/v1/seal_owner_activation_config`;
  const read = await fetch(`${base}?id=eq.1&select=id,owner_game_name,activation_code_hash,activated,failed_attempts,locked_until`, { headers });
  if (!read.ok) return json({ error: "database_read_failed" }, 502);
  const rows = await read.json();
  const config = rows?.[0];
  if (!config) return json({ error: "activation_not_provisioned" }, 503);
  if (!config.owner_game_name) return json({ error: "owner_identity_not_configured" }, 409);
  if (config.activated) {
    if (sender.toLowerCase() === String(config.activated_game_name).trim().toLowerCase())
      return json({ role: "owner", activated: true, game_name: config.activated_game_name });
    return json({ error: "activation_already_used" }, 403);
  }
  if (config.locked_until && Date.parse(config.locked_until) > Date.now()) {
    return json({ error: "temporarily_locked" }, 423);
  }

  const senderMatches = sender.toLowerCase() === String(config.owner_game_name).trim().toLowerCase();
  const codeMatches = equalConstantTime(await sha256(code), config.activation_code_hash);
  if (!senderMatches || !codeMatches) {
    const attempts = Number(config.failed_attempts ?? 0) + 1;
    const patch = {
      failed_attempts: attempts,
      locked_until: attempts >= 10 ? new Date(Date.now() + 15 * 60 * 1000).toISOString() : null,
      updated_at: new Date().toISOString(),
    };
    await fetch(`${base}?id=eq.1&activated=eq.false`, {
      method: "PATCH", headers: { ...headers, prefer: "return=minimal" }, body: JSON.stringify(patch),
    });
    return json({ error: "activation_denied" }, 403);
  }

  const update = await fetch(`${base}?id=eq.1&activated=eq.false`, {
    method: "PATCH",
    headers: { ...headers, prefer: "return=representation" },
    body: JSON.stringify({
      activated: true,
      activated_game_name: config.owner_game_name,
      activated_at: new Date().toISOString(),
      failed_attempts: 0,
      locked_until: null,
      updated_at: new Date().toISOString(),
    }),
  });
  if (!update.ok) return json({ error: "activation_write_failed" }, 502);
  const updated = await update.json();
  if (!updated?.length) return json({ error: "activation_already_used" }, 409);
  return json({ role: "owner", activated: true, game_name: config.owner_game_name });
});