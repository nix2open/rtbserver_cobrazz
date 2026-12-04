import { useEffect, useState } from "react";

interface Props {
  busy: boolean;
  error: string;
  onClearError?: () => void;
}

export function QueryStatus({ busy, error, onClearError }: Props) {
  const [elapsedMs, setElapsedMs] = useState(0);
  const [copied, setCopied] = useState(false);

  useEffect(() => {
    if (!busy) {
      setElapsedMs(0);
      return;
    }
    const started = performance.now();
    setElapsedMs(0);
    const id = window.setInterval(() => {
      setElapsedMs(performance.now() - started);
    }, 100);
    return () => window.clearInterval(id);
  }, [busy]);

  async function copyError() {
    const text = [
      "Inventory Planning UI error",
      `time: ${new Date().toISOString()}`,
      `url: ${window.location.href}`,
      "",
      error,
    ].join("\n");
    try {
      await navigator.clipboard.writeText(text);
      setCopied(true);
      window.setTimeout(() => setCopied(false), 1500);
    } catch {
      const area = document.createElement("textarea");
      area.value = text;
      document.body.appendChild(area);
      area.select();
      document.execCommand("copy");
      document.body.removeChild(area);
      setCopied(true);
      window.setTimeout(() => setCopied(false), 1500);
    }
  }

  if (!busy && !error) return null;

  return (
    <div className="query-status">
      {busy ? (
        <div className="loader-card" role="status" aria-live="polite">
          <div className="spinner" />
          <div>
            <div className="loader-title">Загрузка данных…</div>
            <div className="loader-timer">{(elapsedMs / 1000).toFixed(1)} с</div>
          </div>
        </div>
      ) : null}
      {error ? (
        <div className="error-card">
          <div className="error-card-head">
            <strong>Ошибка запроса</strong>
            <div className="error-actions">
              <button type="button" className="btn tiny" onClick={copyError}>
                {copied ? "Скопировано" : "Копировать"}
              </button>
              {onClearError ? (
                <button type="button" className="linkish" onClick={onClearError}>
                  Скрыть
                </button>
              ) : null}
            </div>
          </div>
          <pre className="error-body">{error}</pre>
          <div className="muted">Можно отправить текст ошибки администратору.</div>
        </div>
      ) : null}
    </div>
  );
}
