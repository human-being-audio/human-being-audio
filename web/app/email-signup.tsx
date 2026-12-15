import { emailListOn } from "../server/email-list.ts";
import { run } from "../server/runtime.ts";
import EmailSignupForm from "./email-signup-form.tsx";

interface EmailSignupProps {
  readonly id: string;
  readonly invalid?: boolean;
  // The plug-in whose free download the form sits beside: it names the form and its counts.
  readonly product?: { readonly slug: string; readonly name: string };
}

// Absent until the email list is configured; delegates the interactive form to the client island
// while preserving a plain POST fallback when JavaScript is off.
const EmailSignup = async ({
  id,
  invalid = false,
  product,
}: EmailSignupProps) => {
  if (!(await run(emailListOn))) {
    return null;
  }
  return <EmailSignupForm id={id} invalid={invalid} product={product} />;
};

export default EmailSignup;
