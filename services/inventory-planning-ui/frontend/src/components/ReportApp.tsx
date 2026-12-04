import { useCallback, useEffect, useMemo, useRef, useState } from "react";
import {
  api,
  DimMeta,
  FilterClause,
  formatCompact,
  formatNumber,
  MetaResponse,
  Period,
  PeriodPreset,
  QueryResponse,
} from "../lib/api";
import { loadReportState, saveReportState } from "../lib/storage";
import { Chart } from "./Chart";
import { FilterOption, FilterPopover } from "./FilterPopover";
import { QueryStatus } from "./QueryStatus";

const PERIOD_PRESETS: Array<{ id: PeriodPreset; label: string }> = [
  { id: "today", label: "Сегодня" },
  { id: "yesterday", label: "Вчера" },
  { id: "last_7d", label: "7 дней" },
  { id: "last_14d", label: "14 дней" },
  { id: "custom", label: "Свои даты" },
];

const FALLBACK_GROUPS = [
  "Supply",
  "Geo",
  "Device",
  "Format",
  "Auction",
  "Audience",
  "Time",
];

const DEFAULT_METRICS = [
  "bid_requests",
  "uniq_users_sampled",
  "imps",
  "bidfloor_p05",
  "avg_win_cpm",
  "low_confidence",
];

interface ReportState {
  period: Period;
  filters: Record<string, string[]>;
  groupBy: string[];
  metrics: string[];
  limit: number;
  orderField: string;
  orderDir: "asc" | "desc";
  chartMetric: string;
}

const INITIAL: ReportState = {
  period: { preset: "yesterday" },
  filters: {},
  groupBy: [],
  metrics: DEFAULT_METRICS,
  limit: 200,
  orderField: "bid_requests",
  orderDir: "desc",
  chartMetric: "bid_requests",
};

interface Props {
  userLabel: string;
  onLogout: () => void;
}

export function ReportApp({ userLabel, onLogout }: Props) {
  const [meta, setMeta] = useState<MetaResponse | null>(null);
  const [state, setState] = useState<ReportState>(() => loadReportState(INITIAL));
  const [result, setResult] = useState<QueryResponse | null>(null);
  const [series, setSeries] = useState<Array<{ day: string; value: number }>>([]);
  const [error, setError] = useState("");
  const [busy, setBusy] = useState(false);
  const [sidebarOpen, setSidebarOpen] = useState(true);
  const [showMetrics, setShowMetrics] = useState(false);
  const sortRequest = useRef(0);

  const dimMap = useMemo(() => {
    const map: Record<string, DimMeta> = {};
    meta?.dimensions.forEach((d) => {
      map[d.field] = d;
    });
    return map;
  }, [meta]);

  useEffect(() => {
    api.meta().then((m) => {
      setMeta(m);
      setState((prev) => ({
        ...prev,
        metrics: prev.metrics.length ? prev.metrics : m.default_metrics,
      }));
    });
  }, []);

  useEffect(() => {
    saveReportState({
      period: state.period,
      filters: state.filters,
      groupBy: state.groupBy,
      metrics: state.metrics,
      limit: state.limit,
      orderField: state.orderField,
      orderDir: state.orderDir,
      chartMetric: state.chartMetric,
    });
  }, [state]);

  const filtersPayload = useCallback((): FilterClause[] => {
    return Object.entries(state.filters)
      .filter(([, values]) => values.length > 0)
      .map(([field, values]) => ({ field, op: "in", values }));
  }, [state.filters]);

  const queryBody = useCallback(() => {
    return {
      period: state.period,
      timezone: meta?.timezone || "Europe/Moscow",
      filters: filtersPayload(),
      group_by: state.groupBy,
      metrics: state.metrics,
      order_by: [{ field: state.orderField, dir: state.orderDir }],
      limit: state.limit,
    };
  }, [state, meta, filtersPayload]);

  const runQuery = useCallback(async () => {
    if (!state.metrics.length) {
      setError("Выберите хотя бы одну метрику");
      return;
    }
    const reqId = ++sortRequest.current;
    setBusy(true);
    setError("");
    try {
      const body = queryBody();
      const chartMetric = state.metrics.includes(state.chartMetric)
        ? state.chartMetric
        : state.metrics.find((m) => m !== "low_confidence") || state.metrics[0];
      const [q, ts] = await Promise.all([
        api.query(body),
        api.timeSeries({
          period: body.period,
          timezone: body.timezone,
          filters: body.filters,
          metric: chartMetric,
        }),
      ]);
      if (reqId !== sortRequest.current) return;
      setResult(q);
      setSeries(ts.points || []);
    } catch (err) {
      if (reqId !== sortRequest.current) return;
      setError(err instanceof Error ? err.message : "Ошибка запроса");
    } finally {
      if (reqId === sortRequest.current) setBusy(false);
    }
  }, [queryBody, state.metrics, state.chartMetric]);

  const loadFilterOptions = useCallback(
    (field: string) =>
      async (search: string, limit = 500): Promise<FilterOption[]> => {
        return api.filterValues({
          field,
          period: state.period,
          timezone: meta?.timezone || "Europe/Moscow",
          filters: filtersPayload().filter((f) => f.field !== field),
          search,
          limit,
        });
      },
    [state.period, meta, filtersPayload]
  );

  function setFilter(field: string, values: string[]) {
    setState((prev) => ({
      ...prev,
      filters: { ...prev.filters, [field]: values },
    }));
  }

  function toggleSplit(field: string) {
    setState((prev) => {
      if (prev.groupBy.includes(field)) {
        return { ...prev, groupBy: prev.groupBy.filter((f) => f !== field) };
      }
      if (prev.groupBy.length >= 6) return prev;
      return { ...prev, groupBy: [...prev.groupBy, field] };
    });
  }

  function moveSplit(field: string, dir: -1 | 1) {
    setState((prev) => {
      const idx = prev.groupBy.indexOf(field);
      if (idx < 0) return prev;
      const next = [...prev.groupBy];
      const j = idx + dir;
      if (j < 0 || j >= next.length) return prev;
      [next[idx], next[j]] = [next[j], next[idx]];
      return { ...prev, groupBy: next };
    });
  }

  function applyPreset(id: string) {
    const preset = meta?.group_presets.find((p) => p.id === id) as
      | {
          id: string;
          label: string;
          group_by: string[];
          filters?: FilterClause[];
          metrics?: string[];
        }
      | undefined;
    if (!preset) return;
    setState((prev) => {
      const filters = { ...prev.filters };
      if (preset.filters) {
        for (const f of preset.filters) {
          filters[f.field] = f.values.map(String);
        }
      }
      return {
        ...prev,
        groupBy: preset.group_by,
        filters,
        metrics: preset.metrics?.length ? preset.metrics : prev.metrics,
        orderField: preset.metrics?.includes("imps") ? "imps" : prev.orderField,
      };
    });
  }

  function resetAll() {
    setState({ ...INITIAL, metrics: meta?.default_metrics || DEFAULT_METRICS });
    setResult(null);
    setSeries([]);
    setError("");
  }

  function sortBy(col: string) {
    setState((prev) => {
      const nextDir =
        prev.orderField === col ? (prev.orderDir === "asc" ? "desc" : "asc") : "desc";
      const next = { ...prev, orderField: col, orderDir: nextDir as "asc" | "desc" };
      window.setTimeout(() => {
        // queryBody reads from state asynchronously — force via functional run
        void runQueryWith(next);
      }, 0);
      return next;
    });
  }

  async function runQueryWith(next: ReportState) {
    if (!next.metrics.length) {
      setError("Выберите хотя бы одну метрику");
      return;
    }
    const reqId = ++sortRequest.current;
    setBusy(true);
    setError("");
    try {
      const body = {
        period: next.period,
        timezone: meta?.timezone || "Europe/Moscow",
        filters: Object.entries(next.filters)
          .filter(([, values]) => values.length > 0)
          .map(([field, values]) => ({ field, op: "in" as const, values })),
        group_by: next.groupBy,
        metrics: next.metrics,
        order_by: [{ field: next.orderField, dir: next.orderDir }],
        limit: next.limit,
      };
      const chartMetric = next.metrics.includes(next.chartMetric)
        ? next.chartMetric
        : next.metrics.find((m) => m !== "low_confidence") || next.metrics[0];
      const [q, ts] = await Promise.all([
        api.query(body),
        api.timeSeries({
          period: body.period,
          timezone: body.timezone,
          filters: body.filters,
          metric: chartMetric,
        }),
      ]);
      if (reqId !== sortRequest.current) return;
      setResult(q);
      setSeries(ts.points || []);
    } catch (err) {
      if (reqId !== sortRequest.current) return;
      setError(err instanceof Error ? err.message : "Ошибка запроса");
    } finally {
      if (reqId === sortRequest.current) setBusy(false);
    }
  }

  const chips = useMemo(() => {
    const out: Array<{ field: string; value: string; label: string }> = [];
    for (const [field, values] of Object.entries(state.filters)) {
      for (const value of values) {
        out.push({
          field,
          value,
          label: `${dimMap[field]?.label || field}: ${value || "(пусто)"}`,
        });
      }
    }
    return out;
  }, [state.filters, dimMap]);

  const metricLabel = (field: string) =>
    meta?.metrics.find((m) => m.field === field)?.label ||
    dimMap[field]?.label ||
    field;

  const dimGroups = useMemo(() => {
    const groups = meta?.dimension_groups?.map((g) => g.id) || FALLBACK_GROUPS;
    return groups
      .map((id) => ({
        id,
        title: meta?.dimension_groups?.find((g) => g.id === id)?.title || id,
        dims: (meta?.dimensions || []).filter(
          (d) => d.group_ui === id && d.in_scope !== false
        ),
      }))
      .filter((g) => g.dims.length > 0);
  }, [meta]);

  const todayHint =
    state.period.preset === "today" ||
    state.period.preset === "last_7d" ||
    state.period.preset === "last_14d" ||
    state.period.preset === "last_30d";

  return (
    <div className={`report-layout${sidebarOpen ? "" : " sidebar-collapsed"}`}>
      <header className="topbar">
        <div className="topbar-left">
          <button
            type="button"
            className="icon-btn"
            title="Срезы"
            onClick={() => setSidebarOpen((v) => !v)}
          >
            ☰
          </button>
          <div className="brand-block">
            <div className="brand-title">Доступный инвентарь</div>
            <div className="brand-sub">DSP Genius Desk · planning cube</div>
          </div>
        </div>

        <div className="topbar-center">
          <div className="period-seg">
            {PERIOD_PRESETS.map((p) => (
              <button
                key={p.id}
                type="button"
                className={state.period.preset === p.id ? "active" : ""}
                onClick={() =>
                  setState((prev) => ({
                    ...prev,
                    period: {
                      preset: p.id,
                      start: prev.period.start,
                      end: prev.period.end,
                    },
                  }))
                }
              >
                {p.label}
              </button>
            ))}
          </div>
          {state.period.preset === "custom" ? (
            <div className="date-range">
              <input
                type="date"
                value={state.period.start || ""}
                onChange={(e) =>
                  setState((prev) => ({
                    ...prev,
                    period: { ...prev.period, start: e.target.value },
                  }))
                }
              />
              <span>—</span>
              <input
                type="date"
                value={state.period.end || ""}
                onChange={(e) =>
                  setState((prev) => ({
                    ...prev,
                    period: { ...prev.period, end: e.target.value },
                  }))
                }
              />
            </div>
          ) : null}
        </div>

        <div className="topbar-right">
          <button className="btn ghost" type="button" onClick={resetAll}>
            Сбросить
          </button>
          <button
            className="btn ghost"
            type="button"
            disabled={!result || busy}
            onClick={() => api.exportCsv(queryBody())}
          >
            CSV
          </button>
          <button className="btn primary" type="button" disabled={busy} onClick={runQuery}>
            {busy ? "Считаем…" : "Применить"}
          </button>
          <div className="user-chip">
            <span>{userLabel}</span>
            <button type="button" className="linkish" onClick={onLogout}>
              Выйти
            </button>
          </div>
        </div>
      </header>

      <aside className="sidebar">
        <div className="sidebar-section">
          <div className="sidebar-title">Пресеты</div>
          <div className="preset-list">
            {meta?.group_presets.map((p) => (
              <button key={p.id} type="button" onClick={() => applyPreset(p.id)}>
                {p.label}
              </button>
            ))}
          </div>
        </div>

        <div className="sidebar-section">
          <div className="sidebar-title">
            Split by
            <span className="muted">{state.groupBy.length}/6</span>
          </div>
          {state.groupBy.length === 0 ? (
            <div className="hint">Без группировки — одна итоговая строка</div>
          ) : (
            <div className="split-list">
              {state.groupBy.map((field, idx) => (
                <div className="split-chip" key={field}>
                  <span>
                    {idx + 1}. {dimMap[field]?.label || field}
                  </span>
                  <span className="split-actions">
                    <button type="button" onClick={() => moveSplit(field, -1)} title="Выше">
                      ↑
                    </button>
                    <button type="button" onClick={() => moveSplit(field, 1)} title="Ниже">
                      ↓
                    </button>
                    <button type="button" onClick={() => toggleSplit(field)} title="Убрать">
                      ×
                    </button>
                  </span>
                </div>
              ))}
            </div>
          )}
          <label className="quick-split">
            <input
              type="checkbox"
              checked={state.groupBy.includes("event_date")}
              onChange={() => toggleSplit("event_date")}
            />
            По дням
          </label>
        </div>

        {dimGroups.map((group) => (
          <div className="sidebar-section" key={group.id}>
            <div className="sidebar-title">{group.title}</div>
            <div className="dim-list">
              {group.dims.map((dim) => {
                const available = dim.available !== false;
                const selected = state.filters[dim.field] || [];
                if (!available) {
                  return (
                    <div className="dim-row planned" key={dim.field} title={dim.ortb || ""}>
                      <span className="planned-check">○</span>
                      <div className="planned-dim">
                        <div>{dim.label}</div>
                        <div className="hint">OpenRTB: скоро · {dim.ortb}</div>
                      </div>
                    </div>
                  );
                }
                return (
                  <div className="dim-row" key={dim.field}>
                    <label className="split-check" title="Добавить в группировку">
                      <input
                        type="checkbox"
                        checked={state.groupBy.includes(dim.field)}
                        onChange={() => toggleSplit(dim.field)}
                      />
                    </label>
                    <FilterPopover
                      label={dim.label}
                      field={dim.field}
                      selected={selected}
                      staticOptions={
                        dim.field === "user_known" || dim.field === "inventory_type"
                          ? dim.values
                          : undefined
                      }
                      searchable={dim.control !== "tri"}
                      loadOptions={loadFilterOptions(dim.field)}
                      onChange={(values) => setFilter(dim.field, values)}
                    />
                  </div>
                );
              })}
            </div>
          </div>
        ))}

        <div className="sidebar-section">
          <div className="sidebar-title row-between">
            Метрики
            <button type="button" className="linkish" onClick={() => setShowMetrics((v) => !v)}>
              {showMetrics ? "Скрыть" : "Изменить"}
            </button>
          </div>
          {showMetrics ? (
            <div className="metric-checks">
              {meta?.metrics.map((m) => (
                <label key={m.field} title={m.tooltip}>
                  <input
                    type="checkbox"
                    checked={state.metrics.includes(m.field)}
                    onChange={() =>
                      setState((prev) => ({
                        ...prev,
                        metrics: prev.metrics.includes(m.field)
                          ? prev.metrics.filter((x) => x !== m.field)
                          : [...prev.metrics, m.field],
                      }))
                    }
                  />
                  {m.label}
                </label>
              ))}
            </div>
          ) : (
            <div className="hint">{state.metrics.map(metricLabel).join(" · ")}</div>
          )}
          <label className="field-inline">
            Лимит
            <select
              value={state.limit}
              onChange={(e) =>
                setState((prev) => ({ ...prev, limit: Number(e.target.value) }))
              }
            >
              {[50, 100, 200, 500, 1000].map((n) => (
                <option key={n} value={n}>
                  {n}
                </option>
              ))}
            </select>
          </label>
        </div>
      </aside>

      <main className="main-pane">
        {chips.length ? (
          <div className="active-filters">
            {chips.map((chip) => (
              <button
                type="button"
                className="chip"
                key={`${chip.field}:${chip.value}`}
                onClick={() =>
                  setFilter(
                    chip.field,
                    (state.filters[chip.field] || []).filter((v) => v !== chip.value)
                  )
                }
                title="Убрать фильтр"
              >
                {chip.label} <span>×</span>
              </button>
            ))}
            <button type="button" className="linkish" onClick={() => setState((p) => ({ ...p, filters: {} }))}>
              Очистить все
            </button>
          </div>
        ) : null}

        {todayHint ? (
          <div className="notice">Данные за сегодня могут быть неполными — rollup ещё идёт.</div>
        ) : null}

        <QueryStatus busy={busy} error={error} onClearError={() => setError("")} />

        {!result && !busy && !error ? (
          <div className="empty-state">
            Настройте срезы слева и нажмите «Применить».
          </div>
        ) : null}

        {result ? (
          <>
            <div className="result-meta">
              <span>
                {result.meta.period.start} — {result.meta.period.end}
              </span>
              <span>TZ {result.meta.timezone}</span>
              <span>семпл {(result.meta.sample_rate * 100).toFixed(0)}%</span>
              <span>{result.meta.row_count} строк</span>
              <span>{result.meta.elapsed_ms} мс</span>
              {result.meta.low_confidence_rows > 0 ? (
                <span className="warn">
                  мало данных: {result.meta.low_confidence_rows}
                </span>
              ) : null}
              {result.meta.warning ? <span className="warn">{result.meta.warning}</span> : null}
            </div>

            <div className="kpi-strip">
              {result.metrics
                .filter((m) => m !== "low_confidence")
                .slice(0, 6)
                .map((m) => (
                  <button
                    type="button"
                    className={`kpi${state.chartMetric === m ? " active" : ""}`}
                    key={m}
                    onClick={() => {
                      setState((prev) => ({ ...prev, chartMetric: m }));
                      api
                        .timeSeries({
                          period: state.period,
                          timezone: meta?.timezone || "Europe/Moscow",
                          filters: filtersPayload(),
                          metric: m,
                        })
                        .then((ts) => setSeries(ts.points || []))
                        .catch(() => undefined);
                    }}
                    title="Показать на графике"
                  >
                    <div className="kpi-label">{metricLabel(m)}</div>
                    <div className="kpi-value">{formatCompact(result.totals[m])}</div>
                  </button>
                ))}
            </div>

            <Chart
              points={series}
              label={metricLabel(
                state.metrics.includes(state.chartMetric)
                  ? state.chartMetric
                  : state.metrics[0]
              )}
            />

            <div className="table-card">
              <div className="table-card-head">
                <strong>Результат</strong>
                <span className="muted">
                  split:{" "}
                  {result.group_by.length
                    ? result.group_by.map(metricLabel).join(" → ")
                    : "итог"}
                </span>
              </div>
              {result.rows.length === 0 ? (
                <div className="empty-state compact">
                  Нет данных за период / слишком узкий срез
                </div>
              ) : (
                <div className="table-scroll">
                  <table>
                    <thead>
                      <tr>
                        {[...result.group_by, ...result.metrics].map((col) => (
                          <th key={col} onClick={() => sortBy(col)} title={col}>
                            {metricLabel(col)}
                            {state.orderField === col
                              ? state.orderDir === "asc"
                                ? " ↑"
                                : " ↓"
                              : ""}
                          </th>
                        ))}
                      </tr>
                    </thead>
                    <tbody>
                      {result.rows.map((row, idx) => (
                        <tr key={idx}>
                          {[...result.group_by, ...result.metrics].map((col) => (
                            <td
                              key={col}
                              className={
                                result.group_by.includes(col) ? "dim-cell" : "num-cell"
                              }
                            >
                              {col === "low_confidence" ? (
                                Number(row[col]) === 1 ? (
                                  <span className="badge">мало</span>
                                ) : (
                                  "—"
                                )
                              ) : result.group_by.includes(col) ? (
                                String(row[col] ?? "—") || "(пусто)"
                              ) : (
                                formatNumber(row[col])
                              )}
                            </td>
                          ))}
                        </tr>
                      ))}
                    </tbody>
                  </table>
                </div>
              )}
            </div>
          </>
        ) : null}
      </main>
    </div>
  );
}
