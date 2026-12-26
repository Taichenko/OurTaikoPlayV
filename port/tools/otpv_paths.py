# -*- coding: utf-8 -*-
"""Where the asset tools read and write, derived from the checkout so they run on any OS.

  OTPV_UPSTREAM  the OurTaikoPlay checkout with submodules (default <repo>/ref/OurTaikoPlay)
  OTPV_ASSETS    the staged asset folder                   (default <repo>/build/assets)
"""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
UPSTREAM = os.environ.get("OTPV_UPSTREAM") or os.path.join(ROOT, "ref", "OurTaikoPlay")
ASSETS = os.environ.get("OTPV_ASSETS") or os.path.join(ROOT, "build", "assets")

GAME = os.path.join(UPSTREAM, "Assets", "OurTaiko")
SKIN = os.path.join(GAME, "DefaultSkin")
APP_SRC = os.path.join(ROOT, "port", "app", "src")
TOOLS = os.path.join(ROOT, "port", "tools")
CONTRIBUTORS = os.path.join(ROOT, "port", "app", "assets", "title", "Contributors.json")  # contributors_fetch.py's
