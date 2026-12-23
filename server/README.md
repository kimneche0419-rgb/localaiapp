# AiChat Server — server-queued actions, dispatched to your phone

Local AiChat (Android app, `../android-app/`) stays exactly as it is: on-device SLM, no account,
no server. This is a **separate, optional** backend for one thing local AiChat structurally can't
do on its own: queue up an action from anywhere (a browser, later another device) and have it run
on your phone even if the app isn't open, by pushing a notification that wakes the phone's own
existing local engine.

## How it works

```
sign in (Clerk) → create "매일 8시, 오늘 날씨 알려줘" on the dashboard
                → stored in scheduled_actions
                → every 15 min, a Vercel Schedule checks for due actions
                → sends a push (OneSignal) to every device registered to that user
                → the Android app's existing local engine (phone control / model / etc.)
                  runs the prompt, same as its own on-device scheduled tasks do today
```

No third-party *credential* is ever stored here — this isn't "the server acts on your behalf
with a key it holds" (which is what the earlier Kakao/Google Calendar versions of this project
were), it's "the server just tells your phone to do something it can already do." That's a much
smaller trust surface: nothing here can read or write anything outside what you type into the
dashboard and what the Android app already does locally.

## Why the design changed twice before landing here

1. **Google Calendar + Supabase** (first version): Supabase needed interactive browser terms
   acceptance I couldn't do for the user. Routed around it with Neon Postgres (terms already
   accepted on the Vercel account).
2. **Kakao Talk Calendar** (second version): registering a Google Cloud OAuth client requires the
   developer to be a legal adult — a real block, not a tooling gap. Kakao Developers has no such
   age gate, so the integration moved to Kakao Login + Talk Calendar.
3. **Clerk + server-queued phone actions** (this version, by request): decided a Calendar-reading
   integration wasn't actually the feature wanted — a simpler, more "Pickle-like" always-there
   action dispatcher was. Clerk replaces the hand-rolled Kakao-login-as-auth with a proper hosted
   auth provider (no OAuth-provider registration needed at all for *login*). OneSignal replaces
   "push notifications" generally — it can deliver Android push through its own shared Firebase
   project, so no Firebase/Google Cloud project is needed either.

## Current deployment

Live at **https://aichat-hybrid-server.vercel.app** (Vercel project `aichat-hybrid-server`). The
database is migrated (`scheduled_actions`, `device_tokens`, `action_dispatch_log`, `users`) and
`DATABASE_URL` is already set. Still missing: Clerk keys and OneSignal keys — see
below.

## What you need to set up yourself

Both of these are free, email-based signups with no adult-only gate (verified before building
this).

### 1. Clerk (login)

1. [clerk.com](https://clerk.com) → sign up → create an application (any name).
2. **API Keys**: copy **Publishable key** and **Secret key**.
3. **Configure → Paths**: no changes needed, this app already matches Clerk's defaults
   (`/sign-in`, `/sign-up`).

### 2. OneSignal (push to the phone)

1. [onesignal.com](https://onesignal.com) → sign up → **New App/Website**.
2. Platform: **Android** → when asked about Firebase, choose to use **OneSignal's shared Firebase
   project** (skip uploading your own `google-services.json`/service account key).
3. **Settings → Keys & IDs**: copy **OneSignal App ID** and **REST API Key**.

### 3. Set the values and deploy

```bash
cd server
vercel env add NEXT_PUBLIC_CLERK_PUBLISHABLE_KEY production
vercel env add CLERK_SECRET_KEY production
vercel env add ONESIGNAL_APP_ID production
vercel env add ONESIGNAL_REST_API_KEY production
vercel deploy --prod
```

### Try it (web side only, for now)

Visit the deployed URL → sign up with Clerk → `/dashboard` → add "오늘 날씨 알려줘" at some
hour:minute → it'll show up in the list. It won't actually reach a phone yet because the Android
app doesn't register itself as a device or integrate OneSignal's SDK yet — that's the remaining
piece, tracked separately (see "What's NOT built yet" below).

## What's NOT built yet

- **Android-side integration**: the app needs (a) a way to sign in with the same Clerk account —
  planned as opening `/sign-in` in a Custom Tab and handing a server-minted API token back to the
  app via a deep link, since Clerk has no official plain-Android (non-Compose-Multiplatform) SDK;
  (b) the OneSignal Android SDK, to get a player id and `POST /api/devices` with it;
  (c) a push-received handler that runs the pushed prompt through the same code path
  `ScheduledTaskService` already uses, instead of (or alongside) `AlarmManager`-triggered local
  schedules.
- A way to create actions *from the phone itself* (right now only the web dashboard can).

## Local development

```bash
cp .env.example .env.local   # fill in real values (or `vercel env pull .env.local` for the real
                              # DATABASE_URL already set in Vercel)
npm install
npm run dev                  # http://localhost:3000
```

## Adding a second scheduled-action type

Everything funnels through one `prompt` string today (same shape as the Android app's own local
`ScheduledTask`). If a future action needs structured params instead of a free-text prompt, add a
column to `scheduled_actions` (or a `params jsonb` column) rather than overloading `prompt` --
keep `src/app/api/dispatch-actions/route.ts`'s log-before-push order (insert into
`action_dispatch_log` before calling `sendPush`) for any new action type too.
