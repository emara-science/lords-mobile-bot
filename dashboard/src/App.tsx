import { useCallback, useEffect, useMemo, useState, type FormEvent } from "react";
import { supabase } from "./lib/supabase";

type Member = { game_name: string; rank: number | null; power: string | number; kills: string | number; is_active: boolean; last_logout_at: string | null };
type Hunt = { id: number; player_game_name: string; monster_id: number; monster_level: number; hits: number; reported_at: string };
type Alliance = { alliance_id: number; alliance_name: string | null; alliance_tag: string | null; member_count: number; last_synced_at: string };
type SyncState = { members_last_synced_at: string | null; hunts_last_synced_at: string | null; bank_last_synced_at: string | null; next_sync_at: string | null; last_sync_status: string };
type BankAccount = { game_name: string; food: number; stone: number; wood: number; ore: number; gold: number };
type BankRequest = { id: number; game_name: string; request_type: string; resource: string; amount: string | number; status: string; created_at: string };
type BankTransaction = { id: number; game_name: string; transaction_type: string; resource: string; amount_delta: string | number; created_at: string };

const number = (v: string | number | null | undefined) => Number(v ?? 0).toLocaleString("en-US");
const date = (v: string | null | undefined) => v ? new Date(v).toLocaleString("ar-EG", { dateStyle: "medium", timeStyle: "short" }) : "—";

export default function App() {
  const [session, setSession] = useState<any>(null);
  const [loading, setLoading] = useState(true);
  const [busy, setBusy] = useState(false);
  const [authMode, setAuthMode] = useState<"login" | "signup">("login");
  const [email, setEmail] = useState("");
  const [password, setPassword] = useState("");
  const [botToken, setBotToken] = useState("");
  const [error, setError] = useState("");
  const [notice, setNotice] = useState("");
  const [allianceId, setAllianceId] = useState<number | null>(null);
  const [alliance, setAlliance] = useState<Alliance | null>(null);
  const [members, setMembers] = useState<Member[]>([]);
  const [hunts, setHunts] = useState<Hunt[]>([]);
  const [bank, setBank] = useState<BankAccount[]>([]);
  const [requests, setRequests] = useState<BankRequest[]>([]);
  const [transactions, setTransactions] = useState<BankTransaction[]>([]);
  const [sync, setSync] = useState<SyncState | null>(null);
  const [tab, setTab] = useState<"members" | "hunt" | "bank">("members");

  const loadDashboard = useCallback(async () => {
    if (!supabase || !session) return;
    setBusy(true);
    setError("");
    const { data: link, error: linkError } = await supabase.from("seal_bot_app_users").select("alliance_id,role").maybeSingle();
    if (linkError) { setError(linkError.message); setBusy(false); return; }
    if (!link?.alliance_id) { setAllianceId(null); setBusy(false); return; }
    const id = Number(link.alliance_id);
    setAllianceId(id);
    const [a,m,h,b,r,t,s] = await Promise.all([
      supabase.from("seal_bot_alliances").select("*").eq("alliance_id", id).maybeSingle(),
      supabase.from("seal_bot_members").select("game_name,rank,power,kills,is_active,last_logout_at").eq("alliance_id", id).order("power", { ascending: false }),
      supabase.from("seal_bot_hunt_reports").select("id,player_game_name,monster_id,monster_level,hits,reported_at").eq("alliance_id", id).order("reported_at", { ascending: false }).limit(100),
      supabase.from("seal_bot_bank_accounts").select("game_name,food,stone,wood,ore,gold").eq("alliance_id", id).order("game_name"),
      supabase.from("seal_bot_bank_requests").select("id,game_name,request_type,resource,amount,status,created_at").eq("alliance_id", id).order("created_at", { ascending: false }).limit(100),
      supabase.from("seal_bot_bank_transactions").select("id,game_name,transaction_type,resource,amount_delta,created_at").eq("alliance_id", id).order("created_at", { ascending: false }).limit(100),
      supabase.from("seal_bot_sync_state").select("members_last_synced_at,hunts_last_synced_at,bank_last_synced_at,next_sync_at,last_sync_status").eq("alliance_id", id).maybeSingle()
    ]);
    const firstError = [a.error,m.error,h.error,b.error,r.error,t.error,s.error].find(Boolean);
    if (firstError) setError(firstError.message);
    setAlliance(a.data as Alliance | null);
    setMembers((m.data ?? []) as Member[]);
    setHunts((h.data ?? []) as Hunt[]);
    setBank((b.data ?? []) as BankAccount[]);
    setRequests((r.data ?? []) as BankRequest[]);
    setTransactions((t.data ?? []) as BankTransaction[]);
    setSync(s.data as SyncState | null);
    setBusy(false);
  }, [session]);

  useEffect(() => {
    if (!supabase) { setLoading(false); return; }
    supabase.auth.getSession().then(({ data }) => { setSession(data.session); setLoading(false); });
    const { data } = supabase.auth.onAuthStateChange((_event, next) => { setSession(next); setLoading(false); });
    return () => data.subscription.unsubscribe();
  }, []);

  useEffect(() => { if (session) void loadDashboard(); }, [session, loadDashboard]);

  useEffect(() => {
    if (!session || !allianceId) return;
    const timer = window.setInterval(() => void loadDashboard(), 60000);
    return () => window.clearInterval(timer);
  }, [session, allianceId, loadDashboard]);

  const stats = useMemo(() => ({
    members: members.length,
    active: members.filter(m => m.is_active).length,
    hits: hunts.reduce((sum, h) => sum + Number(h.hits || 0), 0)
  }), [members, hunts]);

  async function submitAuth(e: FormEvent) {
    e.preventDefault();
    if (!supabase) return;
    setBusy(true); setError(""); setNotice("");
    const result = authMode === "signup"
      ? await supabase.auth.signUp({ email, password })
      : await supabase.auth.signInWithPassword({ email, password });
    if (result.error) setError(result.error.message);
    else if (authMode === "signup" && !result.data.session) setNotice("تم إنشاء الحساب. راجع بريدك لتأكيده ثم سجّل الدخول.");
    setBusy(false);
  }

  async function linkBot(e: FormEvent) {
    e.preventDefault();
    if (!supabase) return;
    setBusy(true); setError(""); setNotice("");
    const { data, error: linkError } = await supabase.functions.invoke("seal-app-link", { body: { bot_token: botToken.trim() } });
    if (linkError) setError(linkError.message);
    else if (data?.error) setError(data.error === "bot_has_not_synced_yet" ? "شغّل البوت أولًا حتى يرسل بيانات التحالف، ثم اربطه هنا." : data.error);
    else {
      setBotToken("");
      setNotice("تم ربط البوت والتحالف بنجاح.");
      await loadDashboard();
    }
    setBusy(false);
  }

  async function signOut() {
    if (supabase) await supabase.auth.signOut();
    setAllianceId(null); setAlliance(null); setMembers([]); setHunts([]);
  }

  if (!supabase) return <main className="min-h-screen grid place-items-center p-5"><section className="panel max-w-lg p-7 text-center"><h1 className="text-2xl font-black">SEAL ALLIANCE</h1><p className="muted mt-3">إعدادات Supabase ناقصة. أضف VITE_SUPABASE_URL و VITE_SUPABASE_ANON_KEY في ملف البيئة.</p></section></main>;
  if (loading) return <main className="min-h-screen grid place-items-center muted">جاري التحميل...</main>;

  if (!session) return <main className="min-h-screen grid place-items-center p-5">
    <section className="panel w-full max-w-md p-7">
      <div className="text-center mb-7"><div className="text-emerald-300 font-black tracking-[.35em] text-sm">SEAL</div><h1 className="text-3xl font-black mt-2">ALLIANCE</h1><p className="muted mt-2">إدارة التحالف — البنك والصيد والأعضاء</p></div>
      <form onSubmit={submitAuth} className="space-y-3">
        <label className="block text-sm muted">البريد الإلكتروني</label><input className="field" type="email" required value={email} onChange={e=>setEmail(e.target.value)} />
        <label className="block text-sm muted">كلمة المرور</label><input className="field" type="password" minLength={6} required value={password} onChange={e=>setPassword(e.target.value)} />
        <button className="btn w-full mt-2" disabled={busy}>{busy ? "..." : authMode === "login" ? "تسجيل الدخول" : "إنشاء حساب"}</button>
      </form>
      <button className="w-full muted text-sm mt-4" onClick={()=>setAuthMode(authMode==="login"?"signup":"login")}>{authMode==="login"?"ليس لديك حساب؟ أنشئ حسابًا":"لديك حساب؟ سجّل الدخول"}</button>
      {error && <p className="text-red-300 text-sm mt-4">{error}</p>}{notice && <p className="text-emerald-300 text-sm mt-4">{notice}</p>}
    </section>
  </main>;

  if (!allianceId) return <main className="min-h-screen grid place-items-center p-5">
    <section className="panel w-full max-w-lg p-7">
      <div className="text-emerald-300 text-xs font-bold tracking-[.3em]">SEAL ALLIANCE</div>
      <h1 className="text-2xl font-black mt-3">اربط حساب البوت</h1>
      <p className="muted leading-7 mt-3">شغّل البوت بحساب <b className="text-white">Wise Seal</b> أولًا. بعد أول مزامنة ناجحة، الصق رمز الربط الموجود في إعدادات البوت هنا مرة واحدة.</p>
      <form onSubmit={linkBot} className="space-y-3 mt-5">
        <input className="field" type="password" autoComplete="off" placeholder="Bot sync token" value={botToken} onChange={e=>setBotToken(e.target.value)} required />
        <button className="btn w-full" disabled={busy}>{busy?"جاري الربط...":"ربط البوت والتحالف"}</button>
      </form>
      {error && <p className="text-red-300 text-sm mt-4">{error}</p>}{notice && <p className="text-emerald-300 text-sm mt-4">{notice}</p>}
      <button onClick={signOut} className="muted text-sm mt-6">تسجيل الخروج</button>
    </section>
  </main>;

  return <main className="min-h-screen p-4 md:p-8 max-w-7xl mx-auto">
    <header className="flex flex-wrap items-center justify-between gap-4 mb-7">
      <div><div className="text-emerald-300 text-xs font-black tracking-[.35em]">SEAL / ALLIANCE CONTROL</div><h1 className="text-3xl md:text-4xl font-black mt-2">{alliance?.alliance_name || "تحالفك"} <span className="text-slate-500 text-lg">#{allianceId}</span></h1><p className="muted mt-2 text-sm">إدارة التحالف من مكان واحد</p></div>
      <div className="flex gap-2"><button className="btn btn-secondary" onClick={()=>void loadDashboard()} disabled={busy}>{busy?"تحديث...":"تحديث الآن"}</button><button className="btn btn-secondary" onClick={signOut}>خروج</button></div>
    </header>
    <section className="grid grid-cols-1 sm:grid-cols-3 gap-3 mb-5">
      <div className="panel p-5"><p className="muted text-sm">الأعضاء</p><div className="text-3xl font-black mt-2">{number(stats.members)}</div></div>
      <div className="panel p-5"><p className="muted text-sm">نشطون حسب آخر لقطة</p><div className="text-3xl font-black mt-2">{number(stats.active)}</div></div>
      <div className="panel p-5"><p className="muted text-sm">ضربات الصيد المسجلة</p><div className="text-3xl font-black mt-2">{number(stats.hits)}</div></div>
    </section>
    <section className="panel p-4 mb-5 flex flex-wrap gap-x-8 gap-y-3 text-sm">
      <div><span className="muted">آخر تحديث للأعضاء: </span>{date(sync?.members_last_synced_at)}</div>
      <div><span className="muted">آخر إرسال لسجل الصيد المتاح: </span>{date(sync?.hunts_last_synced_at)}</div>
      <div><span className="muted">آخر مزامنة للبنك: </span>{date(sync?.bank_last_synced_at)}</div><div><span className="muted">التحديث التالي للأعضاء: </span>{date(sync?.next_sync_at)}</div>
      <div><span className="muted">الحالة: </span><span className="text-emerald-300">{sync?.last_sync_status || "بانتظار أول مزامنة"}</span></div>
    </section>
    {error && <p className="text-red-300 mb-4">{error}</p>}
    <nav className="flex gap-2 mb-4">
      <button className={tab==="members"?"btn":"btn btn-secondary"} onClick={()=>setTab("members")}>الأعضاء</button>
      <button className={tab==="hunt"?"btn":"btn btn-secondary"} onClick={()=>setTab("hunt")}>SEAL HUNT</button>
      <button className={tab==="bank"?"btn":"btn btn-secondary"} onClick={()=>setTab("bank")}>SEAL BANK</button>
    </nav>
    {tab==="members" && <section className="panel overflow-hidden"><div className="p-5 flex justify-between"><h2 className="font-bold text-lg">قائمة أعضاء التحالف</h2><span className="muted text-sm">{members.length} لاعب</span></div><div className="table-wrap"><table><thead><tr><th>الاسم</th><th>الرتبة</th><th>القوة</th><th>القتلات</th><th>الحالة</th><th>آخر ظهور</th></tr></thead><tbody>{members.map(m=><tr key={m.game_name}><td className="font-semibold">{m.game_name}</td><td>{m.rank ?? "—"}</td><td>{number(m.power)}</td><td>{number(m.kills)}</td><td><span className={m.is_active?"text-emerald-300":"text-slate-500"}>{m.is_active?"ضمن التحالف":"غير موجود حاليًا"}</span></td><td>{date(m.last_logout_at)}</td></tr>)}</tbody></table>{!members.length&&<p className="p-6 muted">لم تصل قائمة الأعضاء بعد. تأكد أن البوت متصل باللعبة.</p>}</div></section>}
    {tab==="hunt" && <section className="panel overflow-hidden"><div className="p-5"><h2 className="font-bold text-lg">تقارير الصيد</h2><p className="muted text-sm mt-1">آخر 100 تقرير وصل إلى حساب البوت</p></div><div className="table-wrap"><table><thead><tr><th>اللاعب</th><th>الوحش</th><th>المستوى</th><th>الضربات</th><th>التاريخ</th></tr></thead><tbody>{hunts.map(h=><tr key={h.id}><td>{h.player_game_name}</td><td>#{h.monster_id}</td><td>{h.monster_level}</td><td>{number(h.hits)}</td><td>{date(h.reported_at)}</td></tr>)}</tbody></table>{!hunts.length&&<p className="p-6 muted">لا توجد تقارير صيد متزامنة حتى الآن.</p>}</div></section>}
    {tab==="bank" && <div className="space-y-4"><section className="panel overflow-hidden"><div className="p-5"><h2 className="font-bold text-lg">أرصدة الأعضاء</h2></div><div className="table-wrap"><table><thead><tr><th>العضو</th><th>طعام</th><th>حجر</th><th>خشب</th><th>خام</th><th>ذهب</th></tr></thead><tbody>{bank.map(a=><tr key={a.game_name}><td>{a.game_name}</td><td>{number(a.food)}</td><td>{number(a.stone)}</td><td>{number(a.wood)}</td><td>{number(a.ore)}</td><td>{number(a.gold)}</td></tr>)}</tbody></table>{!bank.length&&<p className="p-6 muted">جداول البنك السحابية جاهزة؛ مزامنة دفتر البنك المحلي من البوت لم تُفعّل بعد.</p>}</div></section><section className="panel overflow-hidden"><div className="p-5"><h2 className="font-bold text-lg">طلبات البنك</h2></div><div className="table-wrap"><table><thead><tr><th>#</th><th>العضو</th><th>النوع</th><th>المورد</th><th>الكمية</th><th>الحالة</th></tr></thead><tbody>{requests.map(r=><tr key={r.id}><td>{r.id}</td><td>{r.game_name}</td><td>{r.request_type}</td><td>{r.resource}</td><td>{number(r.amount)}</td><td>{r.status}</td></tr>)}</tbody></table>{!requests.length&&<p className="p-6 muted">لا توجد طلبات مسجلة في البنك.</p>}</div></section><section className="panel overflow-hidden"><div className="p-5"><h2 className="font-bold text-lg">سجل المعاملات</h2><p className="muted text-sm mt-1">آخر 100 حركة إيداع أو سحب مؤكدة</p></div><div className="table-wrap"><table><thead><tr><th>العضو</th><th>العملية</th><th>المورد</th><th>الكمية (+ / -)</th><th>التاريخ</th></tr></thead><tbody>{transactions.map(t=><tr key={t.id}><td>{t.game_name}</td><td>{t.transaction_type==="deposit"?"إيداع":"سحب"}</td><td>{t.resource}</td><td>{number(t.amount_delta)}</td><td>{date(t.created_at)}</td></tr>)}</tbody></table>{!transactions.length&&<p className="p-6 muted">لا توجد معاملات مؤكدة حتى الآن.</p>}</div></section></div>}
    <footer className="muted text-xs text-center mt-8">تُرفع تغييرات دفتر البنك تلقائيًا بعد تسجيلها محليًا، وتُحدّث بيانات الأعضاء دوريًا ما دام البوت متصلًا.</footer>
  </main>;
}
