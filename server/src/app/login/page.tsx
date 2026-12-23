/** Google sign-in doubles as this app's only login mechanism -- no separate password or
 * magic-link system, and no second OAuth client just to let someone sign in. */
export default function LoginPage() {
  return (
    <main style={{ padding: 32, maxWidth: 400 }}>
      <h1>로그인</h1>
      <p>Google 계정으로 로그인하면 캘린더 연결 동의도 같은 화면에서 함께 진행돼요.</p>
      <a href="/api/auth/google/start">
        <button style={{ padding: "8px 16px" }}>Google로 로그인</button>
      </a>
    </main>
  );
}
