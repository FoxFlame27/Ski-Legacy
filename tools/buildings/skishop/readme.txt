The ski shop from outside (public/models/village/skishop_out.glb, skishop_lit.glb).
shop.py   models it in Blender (python with bpy; save the scene as m2.blend)
fix.py    m2.blend -> m3.blend: the steel lettering, the parts sorted
bake      ../bake_room.py m3.blend skishop_out.glb 4096 '!LIT_'   and   ../bake_room.py m3.blend skishop_lit.glb 2048 'LIT_'
lit_letters.mjs   the letters' faces as lit acrylic, a part of their own
The game puts it in the old rental cabin's place: Village::newSkiShop (native/src/world/village.cpp).
Behind its windows stands the real room of the shop: ShopRoom::drawOutside (native/src/game/shoproom.cpp).
