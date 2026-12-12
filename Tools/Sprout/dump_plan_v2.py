"""Writes the SPROUT v2 plan (one line per object) to Saved/SproutPlan_v2.txt, for checking."""
import unreal
unreal.EditorLoadingAndSavingUtils.load_map("/Game/Sprout/V2/L_Sprout_v2")
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
d = [a for a in eas.get_all_level_actors() if isinstance(a, unreal.SproutFilmDirector)][0]
d.call_method("RebuildPlan")
path = unreal.Paths.project_saved_dir() + "SproutPlan_v2.txt"
with open(path, "w", encoding="utf-8") as f:
    f.write(d.dump_plan())
unreal.log("##SPROUT plan written to " + path)
