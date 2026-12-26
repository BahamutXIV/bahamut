"""Add the Throw command."""

TABLE = "actions"
ACTION_ID = 22113

# Matches the sql/actions.sql row.
ROW = (
    ("id", ACTION_ID),
    ("name", "throw"),
    ("command_type", 3),
    ("action_type", 1),
    ("action_property", 4),
    ("class_job", 0),
    ("level", 1),
    ("requirements", 3),
    ("valid_user", 0),
    ("main_target", 768),
    ("valid_target", 17152),
    ("is_ranged", 0),
    ("range", 8),
    ("min_range", 0),
    ("best_range", 0),
    ("range_height", 10),
    ("range_width", 2),
    ("aoe_type", 0),
    ("aoe_range", 0),
    ("aoe_min_range", 0),
    ("aoe_cone_angle", 0),
    ("aoe_rotate_angle", 0),
    ("aoe_target", 0),
    ("base_potency", 100),
    ("num_hits", 1),
    ("position_bonus", 0),
    ("proc_requirement", 0),
    ("status_id", 0),
    ("status_duration", 0),
    ("status_chance", 0),
    ("cast_type", 0),
    ("cast_time", 0),
    ("recast_time", 5),
    ("mp_cost", 0),
    ("tp_cost", 0),
    ("animation_type", 1),
    ("effect_animation", 513),
    ("model_animation", 1),
    ("animation_duration", 3),
    ("battle_animation", 16781825),
    ("combo_id1", 0),
    ("combo_id2", 0),
    ("combo_step", 0),
    ("accuracy_mod", 0),
    ("world_master_text_id", 30301),
    ("family", "ability"),
)


def migration_name() -> str:
    return "add the throw command"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        (TABLE,),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    cur.execute(f"SELECT 1 FROM `{TABLE}` WHERE `id` = ?", (ACTION_ID,))
    return cur.fetchone() is None


def migrate(cur, db) -> None:
    if not needs_to_run(cur):
        return
    columns = ", ".join(f"`{column}`" for column, _ in ROW)
    marks = ", ".join("?" for _ in ROW)
    cur.execute(
        f"INSERT INTO `{TABLE}` ({columns}) VALUES ({marks})",
        tuple(value for _, value in ROW),
    )
