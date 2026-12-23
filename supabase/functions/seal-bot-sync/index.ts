import { createClient } from "npm:@supabase/supabase-js@2.90.1";

const cors = {
  "Access-Control-Allow-Origin": "*",
  "Access-Control-Allow-Headers": "authorization, content-type",
  "Access-Control-Allow-Methods": "POST, OPTIONS",
  "Content-Type": "application/json",
};

function reply(status: number, body: Record<string, unknown>) {
  return new Response(JSON.stringify(body), { status, headers: cors });
}

async function sha256(value: string): Promise<string> {
  const bytes = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(value));
  return Array.from(new Uint8Array(bytes), (b) => b.toString(16).padStart(2, "0")).join("");
}

Deno.serve(async (req: Request) => {
  if (req.method === "OPTIONS") return new Response("ok", { headers: cors });
  if (req.method !== "POST") return reply(405, { error: "method_not_allowed" });

  const auth = req.headers.get("authorization") ?? "";
  const token = auth.startsWith("Bearer ") ? auth.slice(7).trim() : "";
  if (token.length < 32 || token.length > 256) return reply(401, { error: "unauthorized" });

  let payload: any;
  try { payload = await req.json(); } catch { return reply(400, { error: "invalid_json" }); }

  const owner = String(payload?.game_name ?? "").trim();
  const ownerNorm = owner.toLowerCase();
  const allianceId = Number(payload?.alliance_id);
  if (!owner || owner.length > 32 || !Number.isSafeInteger(allianceId) || allianceId <= 0) {
    return reply(400, { error: "invalid_identity_or_alliance" });
  }
  if (ownerNorm !== "wise seal".toLowerCase()) return reply(403, { error: "owner_identity_mismatch" });

  const url = Deno.env.get("SUPABASE_URL");
  const secretKeysRaw = Deno.env.get("SUPABASE_SECRET_KEYS");
  let serviceKey = Deno.env.get("SUPABASE_SERVICE_ROLE_KEY") ?? "";
  if (secretKeysRaw) {
    try { serviceKey = JSON.parse(secretKeysRaw).default ?? serviceKey; } catch { /* legacy key fallback */ }
  }
  if (!url || !serviceKey) return reply(500, { error: "server_configuration_missing" });

  const db = createClient(url, serviceKey, { auth: { persistSession: false, autoRefreshToken: false } });
  const tokenHash = await sha256(token);
  const { data: instance, error: lookupError } = await db
    .from("seal_bot_instances")
    .select("id,owner_game_name,enabled,alliance_id")
    .eq("owner_game_name_norm", ownerNorm)
    .eq("token_hash", tokenHash)
    .maybeSingle();

  if (lookupError) return reply(500, { error: "instance_lookup_failed" });
  if (!instance || !instance.enabled) return reply(401, { error: "invalid_bot_token" });

  const members = Array.isArray(payload.members) ? payload.members : [];
  const hunts = Array.isArray(payload.hunts) ? payload.hunts : [];
  if (members.length > 100 || hunts.length > 500) return reply(413, { error: "payload_too_large" });
  if (members.some((m: any) => !m || typeof m.name !== "string" || !m.name.trim() || m.name.length > 32)) {
    return reply(400, { error: "invalid_member_payload" });
  }

  const now = new Date().toISOString();
  const { error: allianceError } = await db.from("seal_bot_alliances").upsert({
    alliance_id: allianceId,
    source_owner_game_name: instance.owner_game_name,
    member_count: members.length,
    last_synced_at: now,
    updated_at: now,
  }, { onConflict: "alliance_id" });
  if (allianceError) return reply(500, { error: "alliance_upsert_failed" });

  if (members.length > 0) {
    const { error: deactivateError } = await db.from("seal_bot_members")
      .update({ is_active: false })
      .eq("alliance_id", allianceId);
    if (deactivateError) return reply(500, { error: "member_snapshot_prepare_failed" });

    const rows = members.map((m: any) => ({
      alliance_id: allianceId,
      game_name: m.name.trim(),
      game_user_id: /^\\d+$/.test(String(m.user_id ?? "")) ? String(m.user_id) : null,
      head_id: Number.isSafeInteger(Number(m.head_id)) ? Number(m.head_id) : null,
      rank: Number.isSafeInteger(Number(m.rank)) ? Number(m.rank) : null,
      power: /^\\d+$/.test(String(m.power ?? "")) ? String(m.power) : "0",
      kills: /^\\d+$/.test(String(m.kills ?? "")) ? String(m.kills) : "0",
      last_logout_at: Number(m.logout_time) > 0
        ? new Date(Number(m.logout_time) * 1000).toISOString()
        : null,
      is_active: true,
      last_seen_at: now,
    }));
    const { error: memberError } = await db.from("seal_bot_members")
      .upsert(rows, { onConflict: "alliance_id,game_name_norm" });
    if (memberError) return reply(500, { error: "member_upsert_failed" });
  }

  let acceptedHunts = 0;
  if (hunts.length > 0) {
    const rows = hunts.map((h: any) => ({
      alliance_id: allianceId,
      bot_owner_game_name: instance.owner_game_name,
      report_serial: Number(h.serial),
      player_game_name: String(h.player_name ?? instance.owner_game_name).slice(0, 32),
      monster_id: Number(h.monster_id) || 0,
      monster_level: Number(h.level) || 0,
      result_code: Number(h.result) || 0,
      hits: Number(h.hits) || 0,
      reported_at: Number(h.timestamp) > 0 ? new Date(Number(h.timestamp) * 1000).toISOString() : now,
    }));
    if (rows.some((h: any) => !Number.isSafeInteger(h.report_serial) || h.report_serial <= 0)) {
      return reply(400, { error: "invalid_hunt_serial" });
    }
    const { data, error: huntError } = await db.from("seal_bot_hunt_reports")
      .upsert(rows, { onConflict: "alliance_id,bot_owner_game_name,report_serial", ignoreDuplicates: true })
      .select("id");
    if (huntError) return reply(500, { error: "hunt_upsert_failed" });
    acceptedHunts = data?.length ?? 0;
  }

  const { error: instanceError } = await db.from("seal_bot_instances").update({
    alliance_id: allianceId,
    last_seen_at: now,
    members_synced_at: members.length ? now : undefined,
    hunts_synced_at: hunts.length ? now : undefined,
    updated_at: now,
  }).eq("id", instance.id);
  if (instanceError) return reply(500, { error: "instance_update_failed" });

  const { error: syncError } = await db.from("seal_bot_sync_state").upsert({
    alliance_id: allianceId,
    members_last_synced_at: members.length ? now : undefined,
    hunts_last_synced_at: hunts.length ? now : undefined,
    next_sync_at: new Date(Date.now() + 12 * 60 * 60 * 1000).toISOString(),
    last_sync_status: "success",
    last_sync_error: null,
    updated_at: now,
  }, { onConflict: "alliance_id" });
  if (syncError) return reply(500, { error: "sync_state_update_failed" });

  return reply(200, {
    ok: true,
    alliance_id: allianceId,
    members_received: members.length,
    hunts_received: hunts.length,
    hunts_inserted: acceptedHunts,
    next_sync_at: new Date(Date.now() + 12 * 60 * 60 * 1000).toISOString(),
  });
});
