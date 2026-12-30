{ pkgs, names ? null }:
let
  inherit (pkgs) lib;
  specs = {
    "cloudpickle" = { version = "3.1.3"; hash = "sha256-FlT08Y5BZEchCmPFwloTXWWikhVqpfpRnfpLr3cm3ds="; url = "https://files.pythonhosted.org/packages/a4/42/3b121b42b114919ffc6195a81c1c7065a465f62f46477fbdb87a07699e51/cloudpickle-3.1.3-py3-none-any.whl"; deps = [  ]; };
    "contourpy" = { version = "1.4.0"; hash = "sha256-QE282SM1E9/RMjtm6lk/75DomfZY9rip7Y6TvQymads="; url = "https://files.pythonhosted.org/packages/35/da/5a6562febc994b2c4bf9d01e57a50458ef8a2051bb3e7b35a00333e0fc26/contourpy-1.4.0-cp314-cp314-manylinux_2_26_aarch64.manylinux_2_28_aarch64.whl"; deps = [ "numpy" ]; };
    "cycler" = { version = "0.12.1"; hash = "sha256-hc73z/Ii2GRBYVKYCEZZcuUTQFmUWbisPMusWoVODTA="; url = "https://files.pythonhosted.org/packages/e7/05/c19819d5e3d95294a6f5947fb9b9629efb316b96de511b418c53d245aae6/cycler-0.12.1-py3-none-any.whl"; deps = [  ]; };
    "fonttools" = { version = "4.69.1"; hash = "sha256-vbYfaKsO7CPHv9iyGtofgaZfC8uCpxQLP1tjopMmWy8="; url = "https://files.pythonhosted.org/packages/4a/36/09ce1d45f49b0ab691c7b29ba7e6fc95fb23f774ab5926cff12d823cac1e/fonttools-4.69.1-cp314-cp314-manylinux2014_aarch64.manylinux_2_17_aarch64.manylinux_2_28_aarch64.whl"; deps = [  ]; };
    "iniconfig" = { version = "2.3.1"; hash = "sha256-kSHiwf2zVSMklb4xlMjf6HzMLV3uRZR7eOaPSZeQ16c="; url = "https://files.pythonhosted.org/packages/56/43/4ca9e49d27a1fcf6bece6f6aec0ea46bb9112489b93d4b688fb415457bdb/iniconfig-2.3.1-py3-none-any.whl"; deps = [  ]; };
    "joblib" = { version = "1.6.0"; hash = "sha256-Pbv59uS1kqI1e4VGCOmA/mOQ0THXqC8BGjd+8uvvero="; url = "https://files.pythonhosted.org/packages/18/53/84099323c2ec4be98d935f63c033ac4151ee83836ca1050ede3b3aadf155/joblib-1.6.0-py3-none-any.whl"; deps = [ "cloudpickle" ]; };
    "kiwisolver" = { version = "1.5.1"; hash = "sha256-NOxGeUBELJlDAW+y1MgdG6hDUe7KLxp4+LyH8boNQUw="; url = "https://files.pythonhosted.org/packages/8a/3e/053bdc3c9abdb8f2606225eda398adca25c0c91ab90add8222a69db65ee0/kiwisolver-1.5.1-cp314-cp314-manylinux_2_24_aarch64.manylinux_2_28_aarch64.whl"; deps = [  ]; };
    "matplotlib" = { version = "3.11.2"; hash = "sha256-vz/nH7+47A4xDgvIU3w0BaAfOPJfk5TtITXmIC/tVCs="; url = "https://files.pythonhosted.org/packages/d4/42/81d5cba4bb39b41b0998efc880e129f2d7cdb94256ca49678fdcd9c21be5/matplotlib-3.11.2-cp314-cp314-manylinux_2_26_aarch64.manylinux_2_28_aarch64.whl"; deps = [ "contourpy" "cycler" "fonttools" "kiwisolver" "numpy" "packaging" "pillow" "pyparsing" "python-dateutil" ]; };
    "narwhals" = { version = "2.29.0"; hash = "sha256-HGmz3DAkD26EjFpnPK/Iav+kQYTsznIeJbcZRmOtENw="; url = "https://files.pythonhosted.org/packages/9e/2b/20b4b463c3795dc390db8fa6ec2b5c3e0aea90a760f813305da4c33dd814/narwhals-2.29.0-py3-none-any.whl"; deps = [  ]; };
    "numpy" = { version = "2.6.0"; hash = "sha256-Bhc2eceEWDC0g59JX1VhdSRLg5rzDvHXO3rc5ptI+ww="; url = "https://files.pythonhosted.org/packages/42/a6/796f0f194a4d275c8044ea3e9002677395d441a7853a98d64c752e549046/numpy-2.6.0-cp314-cp314-manylinux_2_27_aarch64.manylinux_2_28_aarch64.whl"; deps = [  ]; };
    "packaging" = { version = "26.4"; hash = "sha256-gTg2EaCcG8Cwi3bg/Vgp18aCTGWyemruM52hM/QjPqI="; url = "https://files.pythonhosted.org/packages/ba/7b/5504f91c9c2733f693d7759e50ede5d27119d4da7e5836c46d3b5ff81d56/packaging-26.4-py3-none-any.whl"; deps = [  ]; };
    "pandas" = { version = "3.1.2"; hash = "sha256-4u+LzYQwj4Oh4+T3B2scggH6JaF0gcNyWwMBZK/k98o="; url = "https://files.pythonhosted.org/packages/bd/44/e5aeb01e0203aa6596576d6dfc7e1073fc5ce83370c31b5d130de885761e/pandas-3.1.2-cp314-cp314-manylinux_2_24_aarch64.manylinux_2_28_aarch64.whl"; deps = [ "numpy" "python-dateutil" ]; };
    "pillow" = { version = "13.0.0"; hash = "sha256-WTP86lpbpkxob1XIhqEVy/2S8pAEYHhKHnmQn9uv17Y="; url = "https://files.pythonhosted.org/packages/83/16/b603274617b3e6728da3a0133d4fba1ea8d7fbe0c4ea5fef9cbffa398b8b/pillow-13.0.0-cp314-cp314-manylinux_2_27_aarch64.manylinux_2_28_aarch64.whl"; deps = [  ]; };
    "pluggy" = { version = "1.7.0"; hash = "sha256-fdew2IMro8tjLDBpJt7RI0KSEbg2QbNdxcQa0tNPm+w="; url = "https://files.pythonhosted.org/packages/40/9e/2b38731e0fc536806f16490e1a12d7f0dc2a1235aa8cc07bcc75416a7daa/pluggy-1.7.0-py3-none-any.whl"; deps = [  ]; };
    "pygments" = { version = "2.21.1"; hash = "sha256-JavsF+RkrULOgGBqDy+dkJfFmGjhaOxB8oYgwddPFeY="; url = "https://files.pythonhosted.org/packages/1e/69/7571ad1e4f4bc84a53d917d18e4cf0b75c2c71b2ee5baeb44637a91c47f6/pygments-2.21.1-py3-none-any.whl"; deps = [  ]; };
    "pyparsing" = { version = "3.3.4"; hash = "sha256-kI1IC4hOTIQYBn9Hq/TEqQrJILK06UNtbKGAgDN7Law="; url = "https://files.pythonhosted.org/packages/ec/8b/ce4d6756098c77d74e9a6d7c9c3f705d72c66f9e05f4af7a0305c6a2dbb3/pyparsing-3.3.4-py3-none-any.whl"; deps = [  ]; };
    "pyserial" = { version = "3.5"; hash = "sha256-xEUdtro5HKbKKZ+z7HuuZ6XFXd4XCWTHoUzu/sAvLPA="; url = "https://files.pythonhosted.org/packages/07/bc/587a445451b253b285629263eb51c2d8e9bcea4fc97826266d186f96f558/pyserial-3.5-py2.py3-none-any.whl"; deps = [  ]; };
    "pytest" = { version = "9.2.0"; hash = "sha256-B6zc+I7BdPkH3AGvcL9S1JsBS7qwP67q3jHJaxjC5Yg="; url = "https://files.pythonhosted.org/packages/51/39/1f5d8c8877a0fa327db959c19341d4be61660de1ab6b7391f9eb805bcd67/pytest-9.2.0-py3-none-any.whl"; deps = [ "iniconfig" "packaging" "pluggy" "pygments" ]; };
    "python-dateutil" = { version = "4.0.0"; hash = "sha256-peJG9564BHXmkb+Thizq2Y3s2KSYz1O6BRb83A9Q3Bw="; url = "https://files.pythonhosted.org/packages/2f/a9/52b89563d154433d79b51ed1eb4842bf7334cb2696891a7fe135618853d7/python_dateutil-4.0.0-py3-none-any.whl"; deps = [ "tzdata" ]; };
    "scikit-learn" = { version = "1.9.1"; hash = "sha256-tUks8t9SJmkcMmEd6HNLz0IUjGVHrlPH9Oa4R3k63cA="; url = "https://files.pythonhosted.org/packages/c4/6c/06c7eb61a438e389cbf3f7210897069bec5a883dbe03c189ae792781e11a/scikit_learn-1.9.1-cp314-cp314-manylinux_2_27_aarch64.manylinux_2_28_aarch64.whl"; deps = [ "joblib" "narwhals" "numpy" "scipy" "threadpoolctl" ]; };
    "scipy" = { version = "1.17.1"; hash = "sha256-rbJkLgYKZUnDQ2A6OFG6du8LdMyMB5qaWBIcfsn+I1A="; url = "https://files.pythonhosted.org/packages/ef/f2/7cdb8eb308a1a6ae1e19f945913c82c23c0c442a462a46480ce487fdc0ac/scipy-1.17.1-cp314-cp314-manylinux_2_27_aarch64.manylinux_2_28_aarch64.whl"; deps = [ "numpy" ]; };
    "threadpoolctl" = { version = "3.8.0"; hash = "sha256-8bScgnBNUPE/+uAZxyew+k9nkaWPSPBqCcRfrOG+Zto="; url = "https://files.pythonhosted.org/packages/54/1b/831f2de4840a25db1dd7b1afea433ccafe6bb10aca07e13264f2079462d0/threadpoolctl-3.8.0-py3-none-any.whl"; deps = [  ]; };
    "tzdata" = { version = "2026.6"; hash = "sha256-ChDuxuE+8Wtif6vtml8rphpiscZ/MnMF9OfkEqcLSuw="; url = "https://files.pythonhosted.org/packages/0a/66/9a06c2227fedfd4919f0eaaa8b94377d9730882a7e4f95823c9a331ab5e1/tzdata-2026.6-py2.py3-none-any.whl"; deps = [  ]; };
  };
  pkgSet = lib.fix (self: lib.mapAttrs (name: s: pkgs.python314Packages.buildPythonPackage {
    pname = name;
    inherit (s) version;
    format = "wheel";
    src = pkgs.fetchurl { url = s.url; hash = s.hash; };
    doCheck = false;
    nativeBuildInputs = [ pkgs.autoPatchelfHook ];
    buildInputs = [ pkgs.stdenv.cc.cc.lib pkgs.zlib ];
    pythonImportsCheck = [ ];
    postInstall = ''rm -rf "$out/lib/python"*/site-packages/docs "$out/lib/python"*/site-packages/tests 2>/dev/null || true'';
    propagatedBuildInputs = map (d: self.${d}) s.deps;
  }) specs);
  allNames = [
    "cloudpickle"
    "contourpy"
    "cycler"
    "fonttools"
    "iniconfig"
    "joblib"
    "kiwisolver"
    "matplotlib"
    "narwhals"
    "numpy"
    "packaging"
    "pandas"
    "pillow"
    "pluggy"
    "pygments"
    "pyparsing"
    "pyserial"
    "pytest"
    "python-dateutil"
    "scikit-learn"
    "scipy"
    "threadpoolctl"
    "tzdata"
  ];
  selectedNames = if names == null then allNames else names;
in
pkgs.python314.withPackages (_: map (n: pkgSet.${n}) selectedNames)
