import { getStoredToken, setStoredToken } from "./storage";

export type PeriodPreset =
  | "today"
  | "yesterday"
  | "last_7d"
  | "last_14d"
  | "last_30d"
  | "custom";

export interface Period {
  preset: PeriodPreset;
  start?: string;
  end?: string;
}

export interface FilterClause {
  field: string;
  op?: string;
  values: Array<string | number>;
}

export interface DimMeta {
  field: string;
  label: string;
  filter?: boolean;
  group?: boolean;
  control?: string;
  available?: boolean;
  in_scope?: boolean;
  ortb?: string;
  group_ui?: string;
  values?: Array<{ value: string; label: string }>;
}

export interface MetaResponse {
  app_name: string;
  timezone: string;
  sample_rate: number;
  min_date?: string;
  max_date?: string;
  dimension_groups?: Array<{ id: string; title: string }>;
  dimensions: DimMeta[];
  metrics: Array<{ field: string; label: string; tooltip: string }>;
  default_metrics: string[];
  group_presets: Array<{
    id: string;
    label: string;
    group_by: string[];
    filters?: FilterClause[];
    metrics?: string[];
  }>;
  user: { email: string; display_name?: string };
}

export interface QueryResponse {
  meta: {
    sample_rate: number;
    is_extrapolated: boolean;
    sample_tier: string;
    timezone: string;
    period: { start: string; end: string };
    row_count: number;
    low_confidence_rows: number;
    elapsed_ms: number;
    warning?: string;
    max_event_date?: string;
  };
  totals: Record<string, number | string | null>;
  rows: Array<Record<string, unknown>>;
  group_by: string[];
  metrics: string[];
}

async function request<T>(path: string, init?: RequestInit): Promise<T> {
  const headers: Record<string, string> = {
    "Content-Type": "application/json",
    ...(init?.headers as Record<string, string> | undefined),
  };
  const token = getStoredToken();
  if (token) headers.Authorization = `Bearer ${token}`;

  const resp = await fetch(path, {
    credentials: "include",
    ...init,
    headers,
  });

  if (resp.status === 401) {
    setStoredToken(null);
    const err = await resp.json().catch(() => ({ detail: "Требуется авторизация" }));
    throw Object.assign(new Error(err.detail || "Требуется авторизация"), { status: 401 });
  }
  if (!resp.ok) {
    const err = await resp.json().catch(() => ({ detail: resp.statusText }));
    let detail = "Ошибка запроса";
    if (typeof err.detail === "string") detail = err.detail;
    else if (Array.isArray(err.detail)) {
      detail = err.detail
        .map((x: { msg?: string } | string) =>
          typeof x === "string" ? x : x.msg || JSON.stringify(x)
        )
        .join("; ");
    } else if (err.detail != null) detail = JSON.stringify(err.detail);
    throw new Error(`HTTP ${resp.status} ${path}: ${detail}`);
  }
  if (resp.headers.get("content-type")?.includes("text/csv")) {
    return resp as unknown as T;
  }
  return resp.json();
}

export const api = {
  me: () => request<{ email: string; display_name?: string }>("/api/v1/auth/me"),
  login: async (login: string, password: string) => {
    const res = await request<{
      email: string;
      display_name?: string;
      token?: string;
    }>("/api/v1/auth/login", {
      method: "POST",
      body: JSON.stringify({ login, password }),
    });
    if (res.token) setStoredToken(res.token);
    return res;
  },
  logout: async () => {
    try {
      await request("/api/v1/auth/logout", { method: "POST", body: "{}" });
    } finally {
      setStoredToken(null);
    }
  },
  meta: () => request<MetaResponse>("/api/v1/meta"),
  filterValues: (body: unknown) =>
    request<Array<{ value: string; label: string; bid_requests: number }>>(
      "/api/v1/filter-values",
      { method: "POST", body: JSON.stringify(body) }
    ),
  query: (body: unknown) =>
    request<QueryResponse>("/api/v1/query", {
      method: "POST",
      body: JSON.stringify(body),
    }),
  timeSeries: (body: unknown) =>
    request<{ points: Array<{ day: string; value: number }> }>("/api/v1/time_series", {
      method: "POST",
      body: JSON.stringify(body),
    }),
  exportCsv: async (body: unknown) => {
    const headers: Record<string, string> = { "Content-Type": "application/json" };
    const token = getStoredToken();
    if (token) headers.Authorization = `Bearer ${token}`;
    const resp = await fetch("/api/v1/export.csv", {
      method: "POST",
      credentials: "include",
      headers,
      body: JSON.stringify(body),
    });
    if (!resp.ok) throw new Error("Не удалось скачать CSV");
    const blob = await resp.blob();
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url;
    a.download = "inventory.csv";
    a.click();
    URL.revokeObjectURL(url);
  },
};

export function formatNumber(value: unknown): string {
  if (value === null || value === undefined || value === "") return "—";
  const n = Number(value);
  if (Number.isNaN(n)) return String(value);
  if (Math.abs(n) >= 100) {
    return new Intl.NumberFormat("ru-RU", { maximumFractionDigits: 0 }).format(n);
  }
  return new Intl.NumberFormat("ru-RU", { maximumFractionDigits: 2 }).format(n);
}

export function formatCompact(value: unknown): string {
  if (value === null || value === undefined || value === "") return "—";
  const n = Number(value);
  if (Number.isNaN(n)) return String(value);
  return new Intl.NumberFormat("ru-RU", {
    notation: "compact",
    maximumFractionDigits: 1,
  }).format(n);
}
