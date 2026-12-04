-- History of tags.cost_coef changes (Postgres 9.4).
-- Target: postdb00 / database stat / public
--
-- Columns: tag_id, log_date (timestamp), cost_coef.
-- Trigger fires on INSERT and on UPDATE OF cost_coef when the value changes.
-- Seed: one row per existing tag with current cost_coef.

SET lock_timeout = '15s';
SET statement_timeout = '300s';

CREATE TABLE IF NOT EXISTS public.tagpricelog (
  tag_id integer NOT NULL,
  log_date timestamp without time zone NOT NULL DEFAULT clock_timestamp(),
  cost_coef numeric(10, 5) NOT NULL,
  CONSTRAINT tagpricelog_pkey PRIMARY KEY (tag_id, log_date)
);

-- PG 9.4: no CREATE INDEX IF NOT EXISTS.
DO $$
BEGIN
  IF NOT EXISTS (
    SELECT 1 FROM pg_class c
    JOIN pg_namespace n ON n.oid = c.relnamespace
    WHERE c.relname = 'tagpricelog_tag_id_log_date_idx' AND n.nspname = 'public'
  ) THEN
    CREATE INDEX tagpricelog_tag_id_log_date_idx
      ON public.tagpricelog (tag_id, log_date DESC);
  END IF;
END
$$;

CREATE OR REPLACE FUNCTION public.tagpricelog_cost_coef_trg()
RETURNS trigger
LANGUAGE plpgsql
AS $function$
BEGIN
  IF TG_OP = 'INSERT' THEN
    INSERT INTO public.tagpricelog (tag_id, log_date, cost_coef)
    VALUES (NEW.tag_id, clock_timestamp(), COALESCE(NEW.cost_coef, 0));
    RETURN NEW;
  END IF;

  IF TG_OP = 'UPDATE' THEN
    IF NEW.cost_coef IS DISTINCT FROM OLD.cost_coef THEN
      INSERT INTO public.tagpricelog (tag_id, log_date, cost_coef)
      VALUES (NEW.tag_id, clock_timestamp(), COALESCE(NEW.cost_coef, 0));
    END IF;
    RETURN NEW;
  END IF;

  RETURN NEW;
END;
$function$;

DROP TRIGGER IF EXISTS tags_tagpricelog_cost_coef ON public.tags;

CREATE TRIGGER tags_tagpricelog_cost_coef
  AFTER INSERT OR UPDATE OF cost_coef ON public.tags
  FOR EACH ROW
  EXECUTE PROCEDURE public.tagpricelog_cost_coef_trg();

-- Seed current values once (skip tags already present in the log).
INSERT INTO public.tagpricelog (tag_id, log_date, cost_coef)
SELECT t.tag_id, clock_timestamp(), COALESCE(t.cost_coef, 0)
FROM public.tags t
WHERE NOT EXISTS (
  SELECT 1 FROM public.tagpricelog l WHERE l.tag_id = t.tag_id
);
