import { emailList } from "../lib/email-list.ts";

import "./email-signup.css";

interface EmailSignupProps {
  readonly id: string;
  readonly invalid?: boolean;
}

// The list's signup form: a plain POST, so it works without JavaScript. Absent until the list is
// configured. `invalid` shows it again after an address that wasn't one, focused, with the error.
const EmailSignup = ({ id, invalid = false }: EmailSignupProps) => {
  if (emailList() === null) {
    return null;
  }
  const field = `${id}-email`;
  const hint = `${id}-hint`;
  const error = `${id}-error`;
  return (
    <form
      action="/api/email/subscribe"
      className="signup"
      id={id}
      method="post"
    >
      <label htmlFor={field}>Get our email about plugin updates</label>
      <div className="signup__row">
        <input
          aria-describedby={invalid ? `${error} ${hint}` : hint}
          aria-invalid={invalid ? true : undefined}
          autoComplete="email"
          autoFocus={invalid}
          id={field}
          maxLength={254}
          name="email"
          required
          type="email"
        />
        <button className="btn" type="submit">
          Subscribe
        </button>
      </div>
      {invalid && (
        <p className="signup__error" id={error}>
          That isn’t an email address. Check it and try again.
        </p>
      )}
      <p className="muted" id={hint}>
        About one email a month on what changed, plus one when a new plugin
        comes out. We’ll mail you a link to confirm first, and every email has a
        link to leave.
      </p>
      <div aria-hidden="true" className="signup__trap">
        <label>
          Leave this empty
          <input autoComplete="off" name="website" tabIndex={-1} type="text" />
        </label>
      </div>
    </form>
  );
};

export default EmailSignup;
