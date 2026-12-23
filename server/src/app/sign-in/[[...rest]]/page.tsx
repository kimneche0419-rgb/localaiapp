import { SignIn } from "@clerk/nextjs";

export default function SignInPage() {
  return (
    <main style={{ padding: 32, display: "flex", justifyContent: "center" }}>
      <SignIn />
    </main>
  );
}
