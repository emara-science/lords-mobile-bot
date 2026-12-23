import { createClient } from "npm:@supabase/supabase-js@2.90.1";

const headers = {
  "Access-Control-Allow-Origin": "*",
  "Access-Control-Allow-Headers": "authorization, content-type, apikey",
  "Access-Control-Allow-Methods": "POST, OPTIONS",
  "Content-Type": "application/json",
};
function json(status: number, body: Record<string, unknown>) {
  return new Response(JSON.stringify(body), { status, headers });
}
async function sha256(value: string): Promise<string> {
  const bytes = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(value));
  return Array.from(new Uint8Array(bytes), (b) => b.toString(16).padStart(2, "0")).join("");
}
Deno.serve(async (req: Request) => {
  if (req.method === "OPTIONS") return new Response("ok", { headers });
  if (req.method !== "POST") return json(405, { error: "method_not_allowed" });
  const authorization = req.headers.get("authorization") ?? "";
  const jwt = authorization.startsWith("Bearer ") ? authorization.slice(7).trim() : "";
  if (!jwt) return json(401, { error: "login_required" });

  let body: any;
  try { body = await req.json(); } catch { return json(400, { error: "invalid_json" }); }
  const botToken = String(body?.bot_token ?? "").trim();
  if (botToken.length < 32 || botToken.length > 256) return json(400, { error: "invalid_bot_token" });

  const url = Deno.env.get("SUPABASE_URL");
  const secretKeysRaw = Deno.env.get("SUPABASE_SECRET_KEYS");
  let serviceKey = Deno.env.get("SUPABASE_SERVICE_ROLE_KEY") ?? "";
  if (secretKeysRaw) {
    try { serviceKey = JSON.parse(secretKeysRaw).default ?? serviceKey; } catch { /* legacy fallback */ }
  }
  if (!url || !serviceKey) return json(500, { error: "server_configuration_missing" });
  const db = createClient(url, serviceKey, { auth: { persistSession: false, autoRefreshToken: false } });

  const { data: authData, error: authError } = await db.auth.getUser(jwt);
  if (authError || !authData.user) return json(401, { error: "invalid_session" });

  const hash = await sha256(botToken);
  const { data: instance, error: lookupError } = await db.from("seal_bot_instances")
    .select("owner_game_name,alliance_id,enabled")
    .eq("owner_game_name_norm", "wise seal")
    .eq("token_hash", hash)
    .maybeSingle();
  if (lookupError) return json(500, { error: "bot_lookup_failed" });
  if (!instance || !instance.enabled) return json(403, { error: "bot_token_not_recognized" });
  if (!instance.alliance_id) return json(409, { error: "bot_has_not_synced_yet" });

  const { error: linkError } = await db.from("seal_bot_app_users").upsert({
    user_id: authData.user.id,
    alliance_id: instance.alliance_id,
    role: "owner",
    linked_at: new Date().toISOString(),
  }, { onConflict: "user_id" });
  if (linkError) return json(500, { error: "link_failed" });

  return json(200, {
    ok: true,
    alliance_id: instance.alliance_id,
    owner_game_name: instance.owner_game_name,
  });
});
