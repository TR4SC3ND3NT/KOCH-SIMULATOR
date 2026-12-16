# UE 5.8 editor script (R3 weapons): makes the first-person rifle pack's FirstPerson_AnimBP compile without the pack's
# demo Blueprints (BP_DemoCharacter is not in the repository). It deletes the event-graph nodes that read the ADS flag
# from the demo character; UKochTrueFirstPersonComponent::UpdateAuthoredArms sets ADS itself, Speed comes from the pawn.
# Needs VibeUE. Idempotent; needed again only if the pack is re-imported. Lock the asset first.
# Run: UnrealEditor-Cmd KochSimulator.uproject -run=pythonscript -script=<absolute path to this file>
import unreal

PATH = "/Game/FirstPersonRifleAnimations/Demo/FirstPersonArms/Animations/FirstPerson_AnimBP"
GRAPH = "EventGraph"
# BeginPlay: cast to the demo character and store it; update: copy its ADS
DEMO_NODES = ("877F91D9", "E0B27855", "F82050C7", "5B0E42D3", "4BE7CC67", "D7916A94", "AFA3BDF1", "FD816B95", "303FAB3D", "41C8DE8B")


def main():
    unreal.load_asset(PATH)
    service = unreal.BlueprintService
    for node in service.get_nodes_in_graph(PATH, GRAPH, 0, "", False):
        if node.node_id.startswith(DEMO_NODES) and not service.delete_node(PATH, GRAPH, node.node_id):
            unreal.log_error(f"fix_rifle_pack_animbp: could not delete {node.node_title}")
    result = service.compile_blueprint(PATH)
    unreal.log_warning(f"fix_rifle_pack_animbp: compile {result}")
    if not unreal.EditorAssetLibrary.save_asset(PATH, False):
        unreal.log_error("fix_rifle_pack_animbp: not saved (read-only? lock it first)")


main()
