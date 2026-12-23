"""roland_setlist.py: how the Setlist comes into the Zynthian's UI with no file of the Zynthian's changed.

The UI imports every module of the user's folder of controller drivers as it starts (zyngine/ctrldev_user), before it
makes its screens.  This one drives no controller (dev_ids is empty): it adds a screen, and puts its button in the Main
Menu where the MIDI Player's was.  Whatever it needs is looked for first: where the Zynthian is no longer what this was
written for, nothing is touched, the journal says why, and the Zynthian opens without the Setlist."""
import logging
import sys

PACKAGE = "/usr/local/lib/roland-setlist"
ICON = "../../.." + PACKAGE + "/rsetlist/icons/setlist.png"     # from the UI's folder of icons


class roland_setlist:
    dev_ids = []

    @classmethod
    def get_autoload_flag(cls):
        return False


def _install():
    gui = sys.modules.get("zyngui.zynthian_gui")
    if gui is None or getattr(gui.zynthian_gui, "setlist_is_here", False):
        return
    if PACKAGE not in sys.path:
        sys.path.append(PACKAGE)
    import fits
    gone = fits.missing()
    if gone:
        raise RuntimeError("não existe mais " + ", ".join(gone))
    from zyncoder.zyncore import lib_zyncore
    for name in ("zmip_set_flags", "zmop_set_route_from", "zmop_get_route_from", "zmop_set_cc_route", "zmop_send_midi_event"):
        getattr(lib_zyncore, name)
    if lib_zyncore.zmip_get_num_devs() < 24:
        raise RuntimeError("o roteador MIDI tem menos entradas do que tinha")
    from zyngui.zynthian_gui_main_menu import zynthian_gui_main_menu
    ui = gui.zynthian_gui
    from rsetlist.screen import zynthian_gui_setlist
    from rsetlist.engine import hear_ready

    screens = ui.create_screens

    def create_screens(self):
        screens(self)
        try:
            self.screens["setlist"] = zynthian_gui_setlist()
            self.cuia_setlist = lambda params=None: self.show_screen("setlist")
        except Exception:
            logging.exception("Setlist: a tela não abriu; o Zynthian segue sem ela")

    config, node = zynthian_gui_main_menu._get_config, zynthian_gui_main_menu.get_node_toggle_midi_rec

    def with_setlist(self):
        items = config(self)
        try:
            if "setlist" in self.zyngui.screens:
                button = {"title": "Setlist", "icon": ICON, "action": lambda: self.zyngui.show_screen("setlist")}
                at = next((k for k, i in enumerate(items) if i and i["title"].replace("\n", " ") == "MIDI Player"), None)
                if at is None:
                    items.append(button)
                else:
                    items[at] = button
        except Exception:
            logging.exception("Setlist: o Main Menu fica como era")
        return items

    def with_player(self, state=None):
        """the MIDI Player, which gave its place: held down, the button of the MIDI recorder opens it"""
        n = node(self, state)
        if "setlist" in self.zyngui.screens:
            n["bold_action"] = self.zyngui.cuia_screen_midi_recorder
        return n

    hear_ready()
    ui.create_screens = create_screens
    zynthian_gui_main_menu._get_config = with_setlist
    zynthian_gui_main_menu.get_node_toggle_midi_rec = with_player
    ui.setlist_is_here = True


try:
    _install()
except Exception as e:
    logging.error("Setlist: não encaixa neste Zynthian (%s): ele abre sem o Setlist" % e)
