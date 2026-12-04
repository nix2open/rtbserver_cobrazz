interface Props {
  points: Array<{ day: string; value: number }>;
  label?: string;
}

export function Chart({ points, label }: Props) {
  if (points.length < 2) return null;
  const width = 960;
  const height = 180;
  const padX = 28;
  const padY = 20;
  const vals = points.map((p) => Number(p.value) || 0);
  const max = Math.max(...vals, 1);
  const step = (width - padX * 2) / (points.length - 1);
  const line = points
    .map((p, i) => {
      const x = padX + i * step;
      const y = height - padY - (vals[i] / max) * (height - padY * 2);
      return `${i === 0 ? "M" : "L"}${x},${y}`;
    })
    .join(" ");
  const area =
    line +
    ` L${padX + (points.length - 1) * step},${height - padY} L${padX},${height - padY} Z`;

  return (
    <div className="chart-card">
      <div className="chart-head">
        <span>{label || "Динамика"}</span>
        <span className="muted">по дням</span>
      </div>
      <svg viewBox={`0 0 ${width} ${height}`} className="chart-svg" role="img">
        <path d={area} fill="rgba(37, 99, 235, 0.10)" />
        <path d={line} fill="none" stroke="#2563eb" strokeWidth="2.5" />
        {points.map((p, i) => {
          const x = padX + i * step;
          const y = height - padY - (vals[i] / max) * (height - padY * 2);
          return (
            <g key={p.day}>
              <circle cx={x} cy={y} r="3.5" fill="#1d4ed8" />
              {(i === 0 || i === points.length - 1 || points.length <= 8) && (
                <text x={x} y={height - 4} textAnchor="middle" className="chart-tick">
                  {p.day.slice(5)}
                </text>
              )}
            </g>
          );
        })}
      </svg>
    </div>
  );
}
