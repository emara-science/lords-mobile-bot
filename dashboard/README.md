# SEAL ALLIANCE dashboard

## Setup
1. Copy `.env.example` to `.env.local`.
2. Set the Supabase publishable/anon key for project `tkhvtygzsdxynxvapqvs`. Never use a service-role key in this frontend.
3. Run `npm install`, then `npm run dev`.
4. Create an account with email/password. After the bot has completed its first cloud sync, paste the bot sync token into **ربط البوت** once.
5. Deploy to Cloudflare Pages with root directory `dashboard`, build command `npm run build`, output directory `dist`.

The dashboard is read-only for alliance, members, hunt reports, and bank records. Row access is restricted by Supabase RLS to the alliance linked to the signed-in user.
