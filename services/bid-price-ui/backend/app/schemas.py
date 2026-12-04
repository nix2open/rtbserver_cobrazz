"""OpenAPI / Pydantic models for bid_price.json control API."""

from __future__ import annotations

from typing import Any, Literal, Optional

from pydantic import BaseModel, ConfigDict, Field

Mode = Literal["off", "shadow", "margin", "optimal"]
Scope = Literal["canary", "all"]

# Defaults must match FE BidPrice::Config and control.default_config().
DEFAULT_MAX_UPLIFT = 0.15
DEFAULT_MAX_SHADE = 0.30
DEFAULT_MIN_WR_RATIO = 0.85
DEFAULT_SHADE_STEP = 0.05


class SourceSettingsModel(BaseModel):
  model_config = ConfigDict(extra="forbid")

  mode: Mode = Field(
    ...,
    description="Per-source mode. Replaces default_mode for this source_id.",
  )
  percent: int = Field(
    ...,
    ge=0,
    le=100,
    description="Treated traffic share 0..100. Rest is holdout.",
  )


class ScheduleSettingsModel(BaseModel):
  """Hour + budget-aware shade pressure (FE BidPrice::ScheduleConfig)."""

  model_config = ConfigDict(extra="forbid")

  enabled: bool = False
  timezone: str = Field(
    "Europe/Moscow",
    description="Only Europe/Moscow (UTC+3) is supported on FE.",
  )
  peak_start_hour: int = Field(0, ge=0, le=23)
  peak_end_hour: int = Field(9, ge=0, le=24)
  peak_max_shade: float = Field(0.70, ge=0.0, le=1.0)
  peak_min_wr_ratio: float = Field(0.55, ge=0.0, le=1.0)
  offpeak_max_shade: float = Field(0.50, ge=0.0, le=1.0)
  offpeak_min_wr_ratio: float = Field(0.75, ge=0.0, le=1.0)
  budget_catchup_fill_below: float = Field(
    0.50,
    ge=0.0,
    le=1.0,
    description="After peak: if CCG daily_fill_ratio < this, ease toward catchup_*.",
  )
  catchup_max_shade: float = Field(0.20, ge=0.0, le=1.0)
  catchup_min_wr_ratio: float = Field(0.90, ge=0.0, le=1.0)
  catchup_ramp_hours: float = Field(6.0, gt=0.0)


class BidPriceConfigModel(BaseModel):
  """Runtime bid_price.json — all recommend knobs live here (no FE hardcode)."""

  model_config = ConfigDict(extra="forbid")

  default_mode: Mode = Field(
    "off",
    description=(
      "Default for ALL source_id not listed in sources{} "
      "(new SSP inherit this without editing JSON)."
    ),
  )
  default_percent: int = Field(
    0,
    ge=0,
    le=100,
    description=(
      "Treated % for sources without an explicit sources{} entry. "
      "100 = full traffic on default_mode; rest is holdout."
    ),
  )
  max_uplift: float = Field(
    DEFAULT_MAX_UPLIFT,
    ge=0.0,
    description="Optimal-only: max raise as fraction of original (0.15 = +15%).",
  )
  max_shade: float = Field(
    DEFAULT_MAX_SHADE,
    ge=0.0,
    description=(
      "Upper bound on shade depth as fraction of original "
      "(0.5 = may go down to 50%). Effective shade is also limited by min_wr_ratio. "
      "Fallback when schedule.enabled is false."
    ),
  )
  min_wr_ratio: float = Field(
    DEFAULT_MIN_WR_RATIO,
    ge=0.0,
    le=1.0,
    description=(
      "Reject recommend candidates with predicted P(win) < "
      "min_wr_ratio * P(win|original). Lower → deeper shade allowed. "
      "Fallback when schedule.enabled is false."
    ),
  )
  shade_step: float = Field(
    DEFAULT_SHADE_STEP,
    gt=0.0,
    le=1.0,
    description="Grid step for relative price u in Model::recommend.",
  )
  schedule: Optional[ScheduleSettingsModel] = Field(
    None,
    description=(
      "Optional hour/budget shade schedule. Absent or enabled=false → "
      "root max_shade/min_wr_ratio only."
    ),
  )
  sources: dict[str, SourceSettingsModel] = Field(
    default_factory=dict,
    description=(
      "Per source_id (= OpenRTB src=) overrides only. "
      "Empty = every src uses default_mode/default_percent."
    ),
  )


class ConfigPutBody(BaseModel):
  config: BidPriceConfigModel
  scope: Scope = "canary"


class DisableBody(BaseModel):
  disabled: bool = Field(..., description="true → touch kill-switch on FE")
  scope: Scope = "canary"


class KnobInfo(BaseModel):
  key: str
  type: str
  default: Any
  minimum: Optional[float] = None
  maximum: Optional[float] = None
  description: str
  applies_to: str = Field(
    ...,
    description="Where the knob is consumed (fe_recommend | traffic | ui)",
  )


class KnobsResponse(BaseModel):
  """Catalog of tunable bid_price.json fields for UI / clients."""

  knobs: list[KnobInfo]
  allowed_modes: list[str]
  scopes: list[str]
  openapi_docs: str = "/docs"
  openapi_redoc: str = "/redoc"
  openapi_json: str = "/openapi.json"


def knobs_catalog() -> KnobsResponse:
  return KnobsResponse(
    allowed_modes=["off", "shadow", "margin", "optimal"],
    scopes=["canary", "all"],
    knobs=[
      KnobInfo(
        key="default_mode",
        type="enum",
        default="off",
        description="Fallback mode when source has no sources[] block.",
        applies_to="traffic",
      ),
      KnobInfo(
        key="default_percent",
        type="int",
        default=0,
        minimum=0,
        maximum=100,
        description="Fallback treated percent.",
        applies_to="traffic",
      ),
      KnobInfo(
        key="max_shade",
        type="float",
        default=DEFAULT_MAX_SHADE,
        minimum=0.0,
        maximum=1.0,
        description="Max relative shade depth (recommend u_min = -max_shade).",
        applies_to="fe_recommend",
      ),
      KnobInfo(
        key="max_uplift",
        type="float",
        default=DEFAULT_MAX_UPLIFT,
        minimum=0.0,
        maximum=1.0,
        description="Max relative uplift in optimal mode.",
        applies_to="fe_recommend",
      ),
      KnobInfo(
        key="min_wr_ratio",
        type="float",
        default=DEFAULT_MIN_WR_RATIO,
        minimum=0.0,
        maximum=1.0,
        description="Predicted-WR floor vs baseline; main lever for shade depth.",
        applies_to="fe_recommend",
      ),
      KnobInfo(
        key="shade_step",
        type="float",
        default=DEFAULT_SHADE_STEP,
        minimum=0.001,
        maximum=1.0,
        description="Recommend grid step for relative price.",
        applies_to="fe_recommend",
      ),
      KnobInfo(
        key="schedule.enabled",
        type="bool",
        default=False,
        description="Enable hour/budget-aware shade schedule (MSK).",
        applies_to="fe_recommend",
      ),
      KnobInfo(
        key="schedule.peak_start_hour",
        type="int",
        default=0,
        minimum=0,
        maximum=23,
        description="Peak window start hour inclusive (MSK).",
        applies_to="fe_recommend",
      ),
      KnobInfo(
        key="schedule.peak_end_hour",
        type="int",
        default=9,
        minimum=0,
        maximum=24,
        description="Peak window end hour exclusive (MSK).",
        applies_to="fe_recommend",
      ),
      KnobInfo(
        key="schedule.peak_max_shade",
        type="float",
        default=0.70,
        minimum=0.0,
        maximum=1.0,
        description="max_shade during peak hours.",
        applies_to="fe_recommend",
      ),
      KnobInfo(
        key="schedule.peak_min_wr_ratio",
        type="float",
        default=0.55,
        minimum=0.0,
        maximum=1.0,
        description="min_wr_ratio during peak (lower = deeper shade).",
        applies_to="fe_recommend",
      ),
      KnobInfo(
        key="schedule.offpeak_max_shade",
        type="float",
        default=0.50,
        minimum=0.0,
        maximum=1.0,
        description="max_shade after peak when fill ok / unknown.",
        applies_to="fe_recommend",
      ),
      KnobInfo(
        key="schedule.offpeak_min_wr_ratio",
        type="float",
        default=0.75,
        minimum=0.0,
        maximum=1.0,
        description="min_wr_ratio after peak when fill ok / unknown.",
        applies_to="fe_recommend",
      ),
      KnobInfo(
        key="schedule.budget_catchup_fill_below",
        type="float",
        default=0.50,
        minimum=0.0,
        maximum=1.0,
        description="After peak: ease shade if CCG fill < threshold.",
        applies_to="fe_recommend",
      ),
      KnobInfo(
        key="schedule.catchup_max_shade",
        type="float",
        default=0.20,
        minimum=0.0,
        maximum=1.0,
        description="Target max_shade when fully in catchup.",
        applies_to="fe_recommend",
      ),
      KnobInfo(
        key="schedule.catchup_min_wr_ratio",
        type="float",
        default=0.90,
        minimum=0.0,
        maximum=1.0,
        description="Target min_wr_ratio when fully in catchup.",
        applies_to="fe_recommend",
      ),
      KnobInfo(
        key="schedule.catchup_ramp_hours",
        type="float",
        default=6.0,
        minimum=0.001,
        description="Hours after peak_end to fully ramp catchup.",
        applies_to="fe_recommend",
      ),
      KnobInfo(
        key="sources.<id>.mode",
        type="enum",
        default="off",
        description="Per-source mode override.",
        applies_to="traffic",
      ),
      KnobInfo(
        key="sources.<id>.percent",
        type="int",
        default=0,
        minimum=0,
        maximum=100,
        description="Per-source treated share; 100-percent is holdout.",
        applies_to="traffic",
      ),
    ],
  )
