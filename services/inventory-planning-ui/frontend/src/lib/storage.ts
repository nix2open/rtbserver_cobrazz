const TOKEN_KEY = "inv_plan_token";
const EMAIL_KEY = "inv_plan_email";
const REMEMBER_KEY = "inv_plan_remember_email";
const REPORT_KEY = "inv_plan_report_state";

export function getStoredToken(): string | null {
  try {
    return localStorage.getItem(TOKEN_KEY);
  } catch {
    return null;
  }
}

export function setStoredToken(token: string | null): void {
  try {
    if (!token) localStorage.removeItem(TOKEN_KEY);
    else localStorage.setItem(TOKEN_KEY, token);
  } catch {
    /* ignore quota */
  }
}

export function getRememberedEmail(): string {
  try {
    if (localStorage.getItem(REMEMBER_KEY) !== "1") return "";
    return localStorage.getItem(EMAIL_KEY) || "";
  } catch {
    return "";
  }
}

export function setRememberedEmail(email: string, remember: boolean): void {
  try {
    if (remember) {
      localStorage.setItem(REMEMBER_KEY, "1");
      localStorage.setItem(EMAIL_KEY, email);
    } else {
      localStorage.removeItem(REMEMBER_KEY);
      localStorage.removeItem(EMAIL_KEY);
    }
  } catch {
    /* ignore */
  }
}

export function loadReportState<T>(fallback: T): T {
  try {
    const raw = localStorage.getItem(REPORT_KEY);
    if (!raw) return fallback;
    return { ...fallback, ...JSON.parse(raw) };
  } catch {
    return fallback;
  }
}

export function saveReportState(state: unknown): void {
  try {
    localStorage.setItem(REPORT_KEY, JSON.stringify(state));
  } catch {
    /* ignore */
  }
}
