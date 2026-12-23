"""fits.py: what the Setlist uses of the Zynthian's UI, and whether this Zynthian still has it.

Read from the source, nothing of it run: by the installer (python3 fits.py), and by roland_setlist.py as the UI starts.
What is missing is said, and then the Setlist stays out."""
import ast
import os
import sys

UI = os.environ.get("ZYNTHIAN_UI_DIR", "/zynthian/zynthian-ui")
NEEDED = {
    "zyngui/zynthian_gui.py": {"zynthian_gui": "create_screens show_screen show_screen_reset show_keyboard cuia_screen_midi_recorder"},
    "zyngui/zynthian_gui_main_menu.py": {"zynthian_gui_main_menu": "_get_config get_node_toggle_midi_rec"},
    "zyngui/zynthian_gui_base.py": {"zynthian_gui_base": "show hide build_view back_action switch_select zynpot_cb"},
    "zyngine/zynthian_ctrldev_manager.py": {"zynthian_ctrldev_manager": "update_available_drivers is_input_device_available_to_chains"},
    "zyngine/zynthian_chain_manager.py": {"zynthian_chain_manager": "add_chain add_processor remove_chain remove_processor "
                                          "set_chain_title rebuild_optimisation_cache set_active_chain_by_id stop_unused_engines"},
    "zyngine/zynthian_processor.py": {"zynthian_processor": "set_bank_by_info set_preset load_preset_list get_bank_list"},
    "zyngine/zynthian_state_manager.py": {"zynthian_state_manager": "start_busy end_busy is_busy save_snapshot load_snapshot"},
    "zyngine/zynthian_lv2.py": {None: "get_plugin_presets"},
    "zyngine/zynthian_engine_jalv.py": {"zynthian_engine_jalv_base": "proc_cmd proc_poll_parse_line", "zynthian_engine_jalv": "set_preset"},
    "zynautoconnect/zynthian_autoconnect.py": {None: "request_midi_connect request_audio_connect"},
}


def missing(ui=UI):
    out = []
    for file, owners in NEEDED.items():
        try:
            with open(os.path.join(ui, file), encoding="utf-8") as f:
                tree = ast.parse(f.read())
        except (OSError, SyntaxError) as e:
            out.append("%s (%s)" % (file, type(e).__name__))
            continue
        for owner, names in owners.items():
            body = tree.body if owner is None else next((c.body for c in tree.body if isinstance(c, ast.ClassDef) and c.name == owner), None)
            if body is None:
                out.append("%s: %s" % (file, owner))
                continue
            have = {d.name for d in body if isinstance(d, ast.FunctionDef)}
            out += ["%s: %s" % (file, n) for n in names.split() if n not in have]
    return out


if __name__ == "__main__":
    gone = missing()
    for g in gone:
        print("  não existe mais: " + g)
    sys.exit(1 if gone else 0)
