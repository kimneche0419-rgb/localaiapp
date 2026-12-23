"use client";
import { useState } from "react";
import { supabaseBrowser } from "@/lib/supabase/client";

/** Magic-link sign-in: no password to manage ourselves, no extra OAuth client needed just to let
 * someone sign in to this app (the Google OAuth client registered for /api/auth/google/* is a
 * separate, narrower-purpose grant for Calendar access, not used for login itself). */
export default function LoginPage() {
  const [email, setEmail] = useState("");
  const [sent, setSent] = useState(false);
  const [error, setError] = useState<string | null>(null);

  async function handleSubmit(e: React.FormEvent) {
    e.preventDefault();
    setError(null);
    const { error } = await supabaseBrowser().auth.signInWithOtp({
      email,
      options: { emailRedirectTo: `${window.location.origin}/connect/google` },
    });
    if (error) setError(error.message);
    else setSent(true);
  }

  if (sent) {
    return <main style={{ padding: 32 }}><p>{email}로 로그인 링크를 보냈어요. 메일함을 확인해 주세요.</p></main>;
  }

  return (
    <main style={{ padding: 32, maxWidth: 400 }}>
      <h1>로그인</h1>
      <form onSubmit={handleSubmit}>
        <input
          type="email"
          required
          placeholder="you@example.com"
          value={email}
          onChange={(e) => setEmail(e.target.value)}
          style={{ width: "100%", padding: 8, marginBottom: 12 }}
        />
        <button type="submit" style={{ padding: "8px 16px" }}>로그인 링크 받기</button>
      </form>
      {error && <p style={{ color: "red" }}>{error}</p>}
    </main>
  );
}
