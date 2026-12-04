import { useEffect, useRef, useState } from "react";

export interface FilterOption {
  value: string;
  label: string;
  bid_requests?: number;
}

interface Props {
  label: string;
  field: string;
  selected: string[];
  staticOptions?: FilterOption[];
  loadOptions: (search: string, limit?: number) => Promise<FilterOption[]>;
  onChange: (values: string[]) => void;
  searchable?: boolean;
}

export function FilterPopover({
  label,
  selected,
  staticOptions,
  loadOptions,
  onChange,
  searchable = true,
}: Props) {
  const [open, setOpen] = useState(false);
  const [search, setSearch] = useState("");
  const [options, setOptions] = useState<FilterOption[]>(staticOptions || []);
  const [loading, setLoading] = useState(false);
  const rootRef = useRef<HTMLDivElement>(null);

  useEffect(() => {
    if (!open) return;
    const onDoc = (e: MouseEvent) => {
      if (!rootRef.current?.contains(e.target as Node)) setOpen(false);
    };
    document.addEventListener("mousedown", onDoc);
    return () => document.removeEventListener("mousedown", onDoc);
  }, [open]);

  useEffect(() => {
    if (!open) return;
    if (staticOptions?.length) {
      const q = search.trim().toLowerCase();
      setOptions(
        staticOptions.filter(
          (o) =>
            !q ||
            o.label.toLowerCase().includes(q) ||
            o.value.toLowerCase().includes(q)
        )
      );
      return;
    }
    let cancelled = false;
    setLoading(true);
    const t = window.setTimeout(() => {
      loadOptions(search, 500)
        .then((rows) => {
          if (!cancelled) setOptions(rows);
        })
        .finally(() => {
          if (!cancelled) setLoading(false);
        });
    }, searchable ? 200 : 0);
    return () => {
      cancelled = true;
      window.clearTimeout(t);
    };
  }, [open, search, staticOptions, loadOptions, searchable]);

  const count = selected.length;

  function toggle(value: string) {
    if (selected.includes(value)) onChange(selected.filter((v) => v !== value));
    else onChange([...selected, value]);
  }

  async function selectAllMatching() {
    if (staticOptions?.length) {
      const values = options.map((o) => o.value);
      onChange(Array.from(new Set([...selected, ...values])));
      return;
    }
    setLoading(true);
    try {
      const rows = await loadOptions(search, 5000);
      setOptions(rows.slice(0, 500));
      onChange(Array.from(new Set([...selected, ...rows.map((r) => r.value)])));
    } finally {
      setLoading(false);
    }
  }

  return (
    <div className={`filter-item${count ? " has-value" : ""}`} ref={rootRef}>
      <button
        type="button"
        className="filter-trigger"
        onClick={() => setOpen((v) => !v)}
      >
        <span className="filter-trigger-label">{label}</span>
        {count ? <span className="filter-count">{count}</span> : null}
        <span className="filter-caret">{open ? "▴" : "▾"}</span>
      </button>
      {open ? (
        <div className="filter-popover">
          {searchable ? (
            <input
              className="filter-search"
              placeholder="Поиск (contains)…"
              value={search}
              autoFocus
              onChange={(e) => setSearch(e.target.value)}
            />
          ) : null}
          <div className="filter-options">
            {loading ? <div className="filter-empty">Загрузка…</div> : null}
            {!loading && options.length === 0 ? (
              <div className="filter-empty">Нет значений</div>
            ) : null}
            {options.map((opt) => (
              <label key={opt.value} className="filter-option">
                <input
                  type="checkbox"
                  checked={selected.includes(opt.value)}
                  onChange={() => toggle(opt.value)}
                />
                <span className="filter-option-label" title={opt.value}>
                  {opt.label || "(пусто)"}
                </span>
                {opt.bid_requests != null ? (
                  <span className="filter-option-meta">
                    {new Intl.NumberFormat("ru-RU", { notation: "compact" }).format(
                      opt.bid_requests
                    )}
                  </span>
                ) : null}
              </label>
            ))}
          </div>
          <div className="filter-popover-footer">
            <div className="filter-footer-left">
              <button type="button" className="linkish" onClick={() => onChange([])}>
                Сбросить
              </button>
              <button
                type="button"
                className="linkish"
                onClick={selectAllMatching}
                disabled={loading}
                title={
                  search
                    ? "Выбрать все значения, содержащие поисковую строку"
                    : "Выбрать все значения среза"
                }
              >
                Выбрать все
              </button>
            </div>
            <button type="button" className="btn tiny" onClick={() => setOpen(false)}>
              Готово
            </button>
          </div>
        </div>
      ) : null}
    </div>
  );
}
