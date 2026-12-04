import { FormEvent, useEffect, useState } from "react";
import { api } from "./lib/api";
import {
  getRememberedEmail,
  setRememberedEmail,
  setStoredToken,
} from "./lib/storage";
import { ReportApp } from "./components/ReportApp";

type AuthState = "loading" | "anon" | "ok";

export function App() {
  const [auth, setAuth] = useState<AuthState>("loading");
  const [email, setEmail] = useState("");

  useEffect(() => {
    api
      .me()
      .then((u) => {
        setEmail(u.display_name || u.email);
        setAuth("ok");
      })
      .catch(() => {
        setStoredToken(null);
        setAuth("anon");
      });
  }, []);

  if (auth === "loading") {
    return (
      <div className="login-page">
        <div className="login-card muted">Проверяем сессию…</div>
      </div>
    );
  }

  if (auth === "anon") {
    return (
      <LoginPage
        onSuccess={(name) => {
          setEmail(name);
          setAuth("ok");
        }}
      />
    );
  }

  return (
    <ReportApp
      userLabel={email}
      onLogout={async () => {
        await api.logout();
        setAuth("anon");
      }}
    />
  );
}

function LoginPage({ onSuccess }: { onSuccess: (name: string) => void }) {
  const [login, setLogin] = useState(getRememberedEmail);
  const [password, setPassword] = useState("");
  const [remember, setRemember] = useState(() => Boolean(getRememberedEmail()));
  const [error, setError] = useState("");
  const [busy, setBusy] = useState(false);

  async function submit(e: FormEvent) {
    e.preventDefault();
    setBusy(true);
    setError("");
    try {
      const res = await api.login(login, password);
      setRememberedEmail(login, remember);
      onSuccess(res.display_name || res.email);
    } catch (err) {
      setError(err instanceof Error ? err.message : "Ошибка входа");
    } finally {
      setBusy(false);
    }
  }

  return (
    <div className="login-page">
      <div className="login-card">
        <div className="login-kicker">Genius Desk</div>
        <h1>Доступный инвентарь</h1>
        <p>Те же логин и пароль, что в platform.geniusdesk.ai</p>
        <form onSubmit={submit}>
          <label className="field">
            E-mail
            <input
              type="email"
              autoComplete="username"
              value={login}
              onChange={(e) => setLogin(e.target.value)}
              required
            />
          </label>
          <label className="field">
            Пароль
            <input
              type="password"
              autoComplete="current-password"
              value={password}
              onChange={(e) => setPassword(e.target.value)}
              required
            />
          </label>
          <label className="remember">
            <input
              type="checkbox"
              checked={remember}
              onChange={(e) => setRemember(e.target.checked)}
            />
            Запомнить e-mail
          </label>
          {error ? <div className="error">{error}</div> : null}
          <button className="btn primary wide" type="submit" disabled={busy}>
            {busy ? "Вход…" : "Войти"}
          </button>
        </form>
        <p className="login-note">Сессия сохраняется на 30 дней.</p>
      </div>
    </div>
  );
}
