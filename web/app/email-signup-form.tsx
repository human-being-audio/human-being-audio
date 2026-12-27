"use client";

import type { ChangeEvent, KeyboardEvent, RefObject, SubmitEvent } from "react";
import {
  startTransition,
  useActionState,
  useEffect,
  useLayoutEffect,
  useOptimistic,
  useRef,
  useState,
} from "react";

import type {
  EmailGhost,
  EmailSuggestion,
  SubscribeReply,
} from "../lib/email-input.ts";
import {
  classifyEmail,
  EMAIL_HTML_PATTERN,
  EMAIL_MAX_LENGTH,
  EMAIL_PLACEHOLDER,
  emailGhostSuffix,
  maskEmailInput,
  parseSubscribeReply,
  SUBSCRIBE_FAILED_MESSAGE,
  suggestEmailCorrection,
} from "../lib/email-input.ts";
import { recallUtm } from "../lib/utm.ts";

export interface EmailSignupFormProps {
  readonly id: string;
  readonly invalid?: boolean;
  readonly product?: { readonly slug: string; readonly name: string };
}

type FieldState = "idle" | "valid" | "sent" | "error";
type ButtonMode = "idle" | "pending" | "sent";

type SubmissionOutcome =
  | { readonly kind: "idle" }
  | {
      readonly attempt: number;
      readonly kind: "error";
      readonly message: string;
      readonly submittedEmail: string;
    }
  | {
      readonly attempt: number;
      readonly email: string;
      readonly kind: "sent";
      readonly optimistic: boolean;
    };

type StatusView =
  | { readonly kind: "empty" }
  | { readonly kind: "error"; readonly message: string }
  | { readonly kind: "sent"; readonly optimistic: boolean }
  | { readonly kind: "unsent"; readonly email: string }
  | { readonly kind: "suggestion"; readonly suggestion: EmailSuggestion }
  | { readonly kind: "complete"; readonly ghost: EmailGhost };

interface SubmitPayload {
  readonly attempt: number;
  readonly email: string;
  readonly formData: FormData;
}

interface ViewInput {
  readonly caretAtEnd: boolean;
  readonly composing: boolean;
  readonly dismissedAttempt: number;
  readonly focused: boolean;
  readonly isPending: boolean;
  readonly localError: string | null;
  readonly overflows: boolean;
  readonly submission: SubmissionOutcome;
  readonly typedOverAttempt: number;
  readonly value: string;
}

const SERVER_INVALID_MESSAGE = "That isn’t an email address.";
const SENT_MESSAGE = "Check your inbox to confirm.";
const REQUEST_TIMEOUT_MS = 15_000;

const BUTTON_LABELS = {
  idle: "Subscribe",
  pending: "Sending…",
  sent: "Sent",
} as const satisfies Record<ButtonMode, string>;

const readVisitSource = (): string => {
  try {
    return recallUtm(window.sessionStorage)?.utm_source ?? "";
  } catch {
    return "";
  }
};

const postSubscribe = async (formData: FormData): Promise<SubscribeReply> => {
  try {
    const response = await fetch("/api/email/subscribe", {
      body: formData,
      headers: { Accept: "application/json" },
      method: "POST",
      signal:
        typeof AbortSignal.timeout === "function"
          ? AbortSignal.timeout(REQUEST_TIMEOUT_MS)
          : undefined,
    });
    const body: unknown = await response.json().catch(() => null);
    return (
      parseSubscribeReply(body) ?? {
        message: SUBSCRIBE_FAILED_MESSAGE,
        status: "failed",
      }
    );
  } catch {
    return { message: SUBSCRIBE_FAILED_MESSAGE, status: "failed" };
  }
};

const subscribeReducer = async (
  _previous: SubmissionOutcome,
  payload: SubmitPayload
): Promise<SubmissionOutcome> => {
  const reply = await postSubscribe(payload.formData);
  switch (reply.status) {
    case "sent": {
      return {
        attempt: payload.attempt,
        email: payload.email,
        kind: "sent",
        optimistic: false,
      };
    }
    case "address":
    case "failed": {
      return {
        attempt: payload.attempt,
        kind: "error",
        message: reply.message,
        submittedEmail: payload.email,
      };
    }
    default: {
      return reply satisfies never;
    }
  }
};

const deriveFieldState = (
  errorMessage: string | null,
  isSent: boolean,
  isValidFormat: boolean
): FieldState => {
  if (errorMessage !== null) {
    return "error";
  }
  if (isSent) {
    return "sent";
  }
  return isValidFormat ? "valid" : "idle";
};

const deriveButtonMode = (isSent: boolean, isPending: boolean): ButtonMode => {
  if (isSent) {
    return "sent";
  }
  return isPending ? "pending" : "idle";
};

// The field holds the next address by now, so only the status line can say that the last one never went.
const deriveUnsentEmail = (
  submission: SubmissionOutcome,
  typedOverAttempt: number,
  value: string
): string | null =>
  submission.kind === "error" &&
  submission.attempt === typedOverAttempt &&
  submission.submittedEmail !== value
    ? submission.submittedEmail
    : null;

const deriveStatusView = (
  errorMessage: string | null,
  isSent: boolean,
  isOptimistic: boolean,
  unsentEmail: string | null,
  suggestion: EmailSuggestion | null,
  ghost: EmailGhost | null
): StatusView => {
  if (errorMessage !== null) {
    return { kind: "error", message: errorMessage };
  }
  if (isSent) {
    return { kind: "sent", optimistic: isOptimistic };
  }
  if (unsentEmail !== null) {
    return { email: unsentEmail, kind: "unsent" };
  }
  if (suggestion !== null) {
    return { kind: "suggestion", suggestion };
  }
  if (ghost?.acceptable === true) {
    return { ghost, kind: "complete" };
  }
  return { kind: "empty" };
};

const deriveView = ({
  caretAtEnd,
  composing,
  dismissedAttempt,
  focused,
  isPending,
  localError,
  overflows,
  submission,
  typedOverAttempt,
  value,
}: ViewInput) => {
  const active =
    submission.kind !== "idle" && submission.attempt > dismissedAttempt
      ? submission
      : null;
  const errorMessage =
    localError ?? (active?.kind === "error" ? active.message : null);
  const isSent = errorMessage === null && active?.kind === "sent";
  const isOptimistic = isSent && active.optimistic;
  const suggestion =
    errorMessage === null && !isSent ? suggestEmailCorrection(value) : null;
  const isValidFormat =
    suggestion === null &&
    value.length > 0 &&
    classifyEmail(value).kind === "ok";
  const ghost =
    focused && !composing && caretAtEnd && !overflows && !isSent
      ? emailGhostSuffix(value)
      : null;
  return {
    buttonMode: deriveButtonMode(isSent, isPending),
    canClear: value.length > 0 && !isPending,
    errorMessage,
    fieldState: deriveFieldState(errorMessage, isSent, isValidFormat),
    ghost,
    isOptimistic,
    isSent,
    status: deriveStatusView(
      errorMessage,
      isSent,
      isOptimistic,
      deriveUnsentEmail(submission, typedOverAttempt, value),
      suggestion,
      ghost
    ),
  };
};

const LeadingGlyph = ({ state }: { readonly state: FieldState }) => {
  switch (state) {
    case "error": {
      return (
        <svg
          aria-hidden="true"
          className="signup__icon"
          fill="none"
          focusable="false"
          height="16"
          viewBox="0 0 16 16"
          width="16"
        >
          <circle
            cx="8"
            cy="8"
            r="6.25"
            stroke="currentColor"
            strokeWidth="1.35"
          />
          <path
            d="M8 4.75v3.75"
            stroke="currentColor"
            strokeLinecap="round"
            strokeWidth="1.5"
          />
          <circle cx="8" cy="11.25" fill="currentColor" r="0.85" />
        </svg>
      );
    }
    case "sent":
    case "valid": {
      return (
        <svg
          aria-hidden="true"
          className="signup__icon"
          fill="none"
          focusable="false"
          height="16"
          viewBox="0 0 16 16"
          width="16"
        >
          <path
            d="M3.25 8.5 6.5 11.75 12.75 4.5"
            stroke="currentColor"
            strokeLinecap="round"
            strokeLinejoin="round"
            strokeWidth="1.6"
          />
        </svg>
      );
    }
    case "idle": {
      return (
        <svg
          aria-hidden="true"
          className="signup__icon"
          fill="none"
          focusable="false"
          height="16"
          viewBox="0 0 16 16"
          width="16"
        >
          <rect
            height="10"
            rx="1.75"
            stroke="currentColor"
            strokeWidth="1.35"
            width="13"
            x="1.5"
            y="3"
          />
          <path
            d="M2.5 4.25 8 8.5l5.5-4.25"
            stroke="currentColor"
            strokeLinecap="round"
            strokeLinejoin="round"
            strokeWidth="1.35"
          />
        </svg>
      );
    }
    default: {
      return state satisfies never;
    }
  }
};

const ClearGlyph = () => (
  <svg
    aria-hidden="true"
    fill="none"
    focusable="false"
    height="12"
    viewBox="0 0 12 12"
    width="12"
  >
    <path
      d="M3 3l6 6M9 3 3 9"
      stroke="currentColor"
      strokeLinecap="round"
      strokeWidth="1.5"
    />
  </svg>
);

const SubmitButton = ({
  fieldState,
  isPending,
  mode,
}: {
  readonly fieldState: FieldState;
  readonly isPending: boolean;
  readonly mode: ButtonMode;
}) => (
  <button
    aria-disabled={isPending || undefined}
    aria-label={BUTTON_LABELS[mode]}
    className="btn signup__submit"
    data-pending={isPending ? "" : undefined}
    data-state={fieldState}
    type="submit"
  >
    <span aria-hidden="true" className="signup__submit-stack">
      {(["idle", "pending", "sent"] as const).map((entry) => (
        <span
          className="signup__submit-label"
          data-active={mode === entry ? "" : undefined}
          key={entry}
        >
          {BUTTON_LABELS[entry]}
        </span>
      ))}
    </span>
  </button>
);

const statusTone = (status: StatusView): string => {
  switch (status.kind) {
    case "error":
    case "unsent": {
      return "error";
    }
    case "sent": {
      return "sent";
    }
    case "suggestion":
    case "complete": {
      return "hint";
    }
    case "empty": {
      return "empty";
    }
    default: {
      return status satisfies never;
    }
  }
};

const StatusRail = ({
  fieldId,
  onCommit,
  status,
  statusId,
}: {
  readonly fieldId: string;
  readonly onCommit: (next: string) => void;
  readonly status: StatusView;
  readonly statusId: string;
}) => (
  <output
    aria-atomic="true"
    aria-live="polite"
    className="signup__status"
    data-pending={status.kind === "sent" && status.optimistic ? "" : undefined}
    data-tone={statusTone(status)}
    htmlFor={fieldId}
    id={statusId}
  >
    {status.kind === "error" && (
      <span className="signup__status-text">{status.message}</span>
    )}
    {status.kind === "sent" && (
      <>
        <span aria-hidden="true" className="signup__dot" />
        <span className="signup__status-text">{SENT_MESSAGE}</span>
      </>
    )}
    {status.kind === "unsent" && (
      <>
        <span className="signup__status-text">
          Couldn’t send to {status.email}.
        </span>
        <button
          className="signup__action"
          onClick={() => {
            onCommit(status.email);
          }}
          type="button"
        >
          Put it back
        </button>
      </>
    )}
    {status.kind === "suggestion" && (
      <>
        <span className="signup__status-text">
          Did you mean @{status.suggestion.domain}?
        </span>
        <button
          className="signup__action"
          onClick={() => {
            onCommit(status.suggestion.suggested);
          }}
          type="button"
        >
          Use it
        </button>
      </>
    )}
    {status.kind === "complete" && (
      <>
        <span className="signup__status-text">
          Complete @{status.ghost.domain}
        </span>
        <button
          className="signup__action mono"
          onClick={() => {
            onCommit(status.ghost.full);
          }}
          onMouseDown={(event) => {
            event.preventDefault();
          }}
          type="button"
        >
          Tab
        </button>
      </>
    )}
  </output>
);

const EmailHint = ({
  hintId,
  product,
}: {
  readonly hintId: string;
  readonly product?: { readonly slug: string; readonly name: string };
}) => (
  <p className="signup__hint muted" id={hintId}>
    {product !== undefined && "Optional: the download needs no address. "}
    About one email a month on what changed
    {product !== undefined && " in our plugins"}, plus one when a new plugin
    comes out. We’ll mail you a link to confirm first, and every email has a
    link to leave.
  </p>
);

interface EmailFieldProps {
  readonly autoFocus: boolean;
  readonly canClear: boolean;
  readonly describedBy: string;
  readonly fieldId: string;
  readonly fieldState: FieldState;
  readonly ghost: EmailGhost | null;
  readonly hasError: boolean;
  readonly inputRef: RefObject<HTMLInputElement | null>;
  readonly isOptimistic: boolean;
  readonly onBlur: () => void;
  readonly onChange: (event: ChangeEvent<HTMLInputElement>) => void;
  readonly onClear: () => void;
  readonly onCompositionEnd: (raw: string, caret: number | null) => void;
  readonly onCompositionStart: () => void;
  readonly onFocus: (input: HTMLInputElement) => void;
  readonly onKeyDown: (event: KeyboardEvent<HTMLInputElement>) => void;
  readonly onSyncCaret: (input: HTMLInputElement) => void;
  readonly value: string;
}

const EmailField = ({
  autoFocus,
  canClear,
  describedBy,
  fieldId,
  fieldState,
  ghost,
  hasError,
  inputRef,
  isOptimistic,
  onBlur,
  onChange,
  onClear,
  onCompositionEnd,
  onCompositionStart,
  onFocus,
  onKeyDown,
  onSyncCaret,
  value,
}: EmailFieldProps) => (
  <div
    className="signup__field"
    data-pending={isOptimistic ? "" : undefined}
    data-state={fieldState}
  >
    <span aria-hidden="true" className="signup__leading">
      <LeadingGlyph state={fieldState} />
    </span>

    <div className="signup__input-wrap">
      {ghost !== null && (
        <span aria-hidden="true" className="signup__mask">
          <span className="signup__mask-typed">{value}</span>
          <span className="signup__mask-ghost">{ghost.suffix}</span>
        </span>
      )}
      <input
        aria-describedby={describedBy}
        aria-invalid={hasError || undefined}
        autoCapitalize="none"
        autoComplete="email"
        autoCorrect="off"
        autoFocus={autoFocus}
        className="signup__input"
        enterKeyHint="send"
        id={fieldId}
        inputMode="email"
        maxLength={EMAIL_MAX_LENGTH}
        name="email"
        onBlur={onBlur}
        onChange={onChange}
        onClick={(event) => {
          onSyncCaret(event.currentTarget);
        }}
        onCompositionEnd={(event) => {
          onCompositionEnd(
            event.currentTarget.value,
            event.currentTarget.selectionStart
          );
        }}
        onCompositionStart={onCompositionStart}
        onFocus={(event) => {
          onFocus(event.currentTarget);
        }}
        onKeyDown={onKeyDown}
        onKeyUp={(event) => {
          onSyncCaret(event.currentTarget);
        }}
        onSelect={(event) => {
          onSyncCaret(event.currentTarget);
        }}
        pattern={EMAIL_HTML_PATTERN}
        placeholder={EMAIL_PLACEHOLDER}
        ref={inputRef}
        required
        spellCheck={false}
        title={`Enter an email address like ${EMAIL_PLACEHOLDER}`}
        type="text"
        value={value}
      />
    </div>

    <span className="signup__trailing">
      <button
        aria-label="Clear email address"
        className="signup__clear"
        data-visible={canClear ? "" : undefined}
        disabled={!canClear}
        onClick={onClear}
        tabIndex={canClear ? 0 : -1}
        type="button"
      >
        <ClearGlyph />
      </button>
    </span>
  </div>
);

const shouldAcceptGhost = (
  event: KeyboardEvent<HTMLInputElement>,
  ghost: EmailGhost | null,
  caretAtEnd: boolean
): boolean =>
  ghost?.acceptable === true &&
  ((event.key === "Tab" && !event.shiftKey) ||
    (event.key === "ArrowRight" && caretAtEnd));

const isCaretAtEnd = (input: HTMLInputElement): boolean => {
  const { selectionEnd: end, selectionStart: start } = input;
  return (
    start !== null &&
    end !== null &&
    start === end &&
    end === input.value.length
  );
};

// Enhanced signup form: starts with an explicit empty value, masks disallowed characters while
// preserving the caret, offers inline domain completion and typo rescue, submits optimistically
// with rollback on failure, and keeps every error/confirmation state inside fixed geometry so the
// page never shifts. Without JavaScript, the same <form> posts directly to /api/email/subscribe.
const EmailSignupForm = ({
  id,
  invalid = false,
  product,
}: EmailSignupFormProps) => {
  const [value, setValue] = useState("");
  const [pendingCaret, setPendingCaret] = useState<{
    readonly index: number;
    readonly rev: number;
  } | null>(null);
  const [focused, setFocused] = useState(false);
  const [caretAtEnd, setCaretAtEnd] = useState(true);
  const [overflows, setOverflows] = useState(false);
  const [composing, setComposing] = useState(false);
  const [localError, setLocalError] = useState<string | null>(
    invalid ? SERVER_INVALID_MESSAGE : null
  );
  const [dismissedAttempt, setDismissedAttempt] = useState(0);
  const [typedOverAttempt, setTypedOverAttempt] = useState(0);

  const formRef = useRef<HTMLFormElement>(null);
  const inputRef = useRef<HTMLInputElement>(null);
  const sourceRef = useRef<HTMLInputElement>(null);
  const attemptRef = useRef(0);
  const handledRollbackRef = useRef(0);
  const editedSinceSubmitRef = useRef(false);

  const [committed, dispatchSubscribe, isPending] = useActionState(
    subscribeReducer,
    { kind: "idle" }
  );
  const [submission, setOptimisticSubmission] = useOptimistic<
    SubmissionOutcome,
    SubmissionOutcome
  >(committed, (_current, next) => next);

  // Enable custom inline validation only after hydration so no-JS keeps native HTML5 validation.
  useEffect(() => {
    if (formRef.current !== null) {
      formRef.current.noValidate = true;
    }
  }, []);

  // Restore the typed address and focus when an optimistic submission rolls back to a server error.
  useEffect(() => {
    if (
      committed.kind === "error" &&
      handledRollbackRef.current !== committed.attempt
    ) {
      handledRollbackRef.current = committed.attempt;
      if (!editedSinceSubmitRef.current) {
        setValue(committed.submittedEmail);
        setPendingCaret((prev) => ({
          index: committed.submittedEmail.length,
          rev: (prev?.rev ?? 0) + 1,
        }));
        inputRef.current?.focus();
      }
    }
  }, [committed]);

  // Restore caret after live masking strips a character, and measure whether the text scrolls.
  useLayoutEffect(() => {
    const input = inputRef.current;
    if (input === null) {
      return;
    }
    if (pendingCaret !== null && document.activeElement === input) {
      input.setSelectionRange(pendingCaret.index, pendingCaret.index);
      setCaretAtEnd(pendingCaret.index === value.length);
    }
    setOverflows(input.scrollWidth > input.clientWidth + 1);
  }, [pendingCaret, value]);

  const view = deriveView({
    caretAtEnd,
    composing,
    dismissedAttempt,
    focused,
    isPending,
    localError,
    overflows,
    submission,
    typedOverAttempt,
    value,
  });

  const markEdited = (): void => {
    editedSinceSubmitRef.current = true;
    setDismissedAttempt(attemptRef.current);
    if (isPending) {
      setTypedOverAttempt(attemptRef.current);
    }
    setLocalError(null);
  };

  const applyMaskedValue = (raw: string, caret: number | null): void => {
    const masked = maskEmailInput(raw, caret);
    markEdited();
    if (masked.stripped && masked.caret !== null) {
      const nextIndex = masked.caret;
      setPendingCaret((prev) => ({
        index: nextIndex,
        rev: (prev?.rev ?? 0) + 1,
      }));
    } else {
      setPendingCaret(null);
    }
    setValue(masked.value);
    if (masked.caret !== null) {
      setCaretAtEnd(masked.caret === masked.value.length);
    }
  };

  const handleChange = (event: ChangeEvent<HTMLInputElement>): void => {
    const input = event.currentTarget;
    if (composing) {
      markEdited();
      setPendingCaret(null);
      setValue(input.value);
      return;
    }
    applyMaskedValue(input.value, input.selectionStart);
  };

  const commitValue = (next: string): void => {
    markEdited();
    setPendingCaret((prev) => ({
      index: next.length,
      rev: (prev?.rev ?? 0) + 1,
    }));
    setValue(next);
    setCaretAtEnd(true);
    inputRef.current?.focus();
  };

  const handleKeyDown = (event: KeyboardEvent<HTMLInputElement>): void => {
    if (composing) {
      return;
    }
    if (
      shouldAcceptGhost(event, view.ghost, caretAtEnd) &&
      view.ghost !== null
    ) {
      event.preventDefault();
      commitValue(view.ghost.full);
      return;
    }
    if (event.key === "Escape" && value.length > 0) {
      event.preventDefault();
      commitValue("");
    }
  };

  const handleSubmit = (event: SubmitEvent<HTMLFormElement>): void => {
    event.preventDefault();
    if (isPending) {
      return;
    }
    if (view.isSent && value.length === 0) {
      inputRef.current?.focus();
      return;
    }
    const currentValue = inputRef.current?.value ?? value;
    const masked = maskEmailInput(currentValue);
    if (masked.value !== value) {
      setValue(masked.value);
    }
    const checked = classifyEmail(masked.value);
    if (checked.kind === "error") {
      setLocalError(checked.message);
      setDismissedAttempt(attemptRef.current);
      inputRef.current?.focus();
      return;
    }

    const source = readVisitSource();
    if (sourceRef.current !== null) {
      sourceRef.current.value = source;
    }
    const formData = new FormData(event.currentTarget);
    formData.set("email", checked.email);
    if (source.length > 0) {
      formData.set("source", source);
    }

    const nextAttempt = attemptRef.current + 1;
    attemptRef.current = nextAttempt;
    editedSinceSubmitRef.current = false;
    setLocalError(null);
    setPendingCaret(null);
    setValue("");

    startTransition(() => {
      setOptimisticSubmission({
        attempt: nextAttempt,
        email: checked.email,
        kind: "sent",
        optimistic: true,
      });
      dispatchSubscribe({
        attempt: nextAttempt,
        email: checked.email,
        formData,
      });
    });
  };

  const fieldId = `${id}-email`;
  const hintId = `${id}-hint`;
  const statusId = `${id}-status`;
  const describedBy =
    view.errorMessage === null ? hintId : `${statusId} ${hintId}`;

  return (
    <form
      action="/api/email/subscribe"
      aria-busy={isPending || undefined}
      className="signup"
      data-pending={isPending ? "" : undefined}
      data-state={view.fieldState}
      id={id}
      method="post"
      onSubmit={handleSubmit}
      ref={formRef}
    >
      <label className="signup__label" htmlFor={fieldId}>
        {product === undefined
          ? "Get our email about plugin updates"
          : `Hear when ${product.name} is updated`}
      </label>

      <div className="signup__row">
        <EmailField
          autoFocus={invalid}
          canClear={view.canClear}
          describedBy={describedBy}
          fieldId={fieldId}
          fieldState={view.fieldState}
          ghost={view.ghost}
          hasError={view.errorMessage !== null}
          inputRef={inputRef}
          isOptimistic={view.isOptimistic}
          onBlur={() => {
            setFocused(false);
          }}
          onChange={handleChange}
          onClear={() => {
            commitValue("");
          }}
          onCompositionEnd={(raw, caret) => {
            setComposing(false);
            applyMaskedValue(raw, caret);
          }}
          onCompositionStart={() => {
            setComposing(true);
          }}
          onFocus={(input) => {
            setFocused(true);
            setCaretAtEnd(isCaretAtEnd(input));
            setOverflows(input.scrollWidth > input.clientWidth + 1);
          }}
          onKeyDown={handleKeyDown}
          onSyncCaret={(input) => {
            setCaretAtEnd(isCaretAtEnd(input));
            setOverflows(input.scrollWidth > input.clientWidth + 1);
          }}
          value={value}
        />

        <SubmitButton
          fieldState={view.fieldState}
          isPending={isPending}
          mode={view.buttonMode}
        />
      </div>

      <StatusRail
        fieldId={fieldId}
        onCommit={commitValue}
        status={view.status}
        statusId={statusId}
      />

      <EmailHint hintId={hintId} product={product} />

      {product !== undefined && (
        <input name="product" type="hidden" value={product.slug} />
      )}
      <input defaultValue="" name="source" ref={sourceRef} type="hidden" />
      <div aria-hidden="true" className="signup__trap">
        <label>
          Leave this empty
          <input
            autoComplete="off"
            defaultValue=""
            name="website"
            tabIndex={-1}
            type="text"
          />
        </label>
      </div>
    </form>
  );
};

export default EmailSignupForm;
