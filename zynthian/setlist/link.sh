#!/bin/sh
# Before each start of the Zynthian's UI: its folder of the user's drivers, which its update takes away, points again to
# the user's data, where roland_setlist.py is.  A folder or link that is there is left as it is.
U=/zynthian/zynthian-ui/zyngine/ctrldev_user
[ -e "$U" ] || { rm -f "$U"; ln -s /zynthian/zynthian-my-data/ctrldev "$U"; }
