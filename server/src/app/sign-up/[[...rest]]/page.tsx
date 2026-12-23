import { SignUp } from "@clerk/nextjs";

export default function SignUpPage() {
  return (
    <main style={{ padding: 32, display: "flex", justifyContent: "center" }}>
      <SignUp />
    </main>
  );
}
