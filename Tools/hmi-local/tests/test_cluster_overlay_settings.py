"""Exercise the packaged settings classes without launching the HMI."""
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest
from zipfile import ZipFile


@unittest.skipUnless(os.environ.get('HMI_OVERLAY_ZIP'), 'Set HMI_OVERLAY_ZIP to the development USB ZIP')
class ClusterOverlaySettingsTest(unittest.TestCase):
    def test_shared_preference_and_readiness(self):
        with TemporaryDirectory() as directory, ZipFile(os.environ['HMI_OVERLAY_ZIP']) as package:
            root = Path(directory)
            jar = package.extract('HMI+/system/hmi/modules/tile-runtime.jar', root)
            proof = root / 'OverlayProof.java'
            proof.write_text('''package moi3.performance;
import java.nio.file.*;

public class OverlayProof {
    public static void main(String[] args) throws Exception {
        int kind = ClusterMapSettings.HIDE_OVERLAYS;
        Path dir = Paths.get(args[0]);
        Path disabled = dir.resolve("cluster-overlays.disabled");
        Path ready = dir.resolve("ready");
        System.setProperty("moi3.cluster.settings.file", dir.resolve("cluster-map.ini").toString());
        System.setProperty("moi3.cluster.overlays.ready.file", ready.toString());
        System.setProperty("moi3.oncar", "true");
        assert !ClusterMapSettings.enabled(kind);
        ClusterMapSettings.toggle(kind);
        assert !Files.exists(disabled);
        Files.createFile(ready);
        ClusterMapSettings.reload();
        assert ClusterMapSettings.enabled(kind) && ClusterMapSettings.checked(kind);
        ClusterMapSettings.toggle(kind);
        assert Files.isRegularFile(disabled);
        System.clearProperty("moi3.oncar");
        ClusterMapSettings.reload();
        for (int source : new int[]{MapSourceSettings.ANDROID_AUTO, MapSourceSettings.CARPLAY, MapSourceSettings.NATIVE}) {
            MapSourceSettings.select(MapSourceSettings.CLUSTER, source);
            ClusterMapSettings.reload();
            assert MapSourceSettings.selected(MapSourceSettings.CLUSTER) == source;
            assert !ClusterMapSettings.checked(kind);
        }
        System.setProperty("moi3.oncar", "true");
        Files.delete(ready);
        ClusterMapSettings.reload();
        ClusterMapSettings.toggle(kind);
        assert Files.exists(disabled);
        Files.createFile(ready);
        ClusterMapSettings.reload();
        ClusterMapSettings.toggle(kind);
        ClusterMapSettings.reload();
        assert ClusterMapSettings.checked(kind) && !Files.exists(disabled);
    }
}
''', encoding='utf-8')
            subprocess.run(['javac', '--release', '8', '-cp', jar, '-d', root, proof], check=True)
            subprocess.run(['java', '-ea', '-Xverify:all', '-cp', str(root) + os.pathsep + jar,
                            'moi3.performance.OverlayProof', root], check=True)


if __name__ == '__main__':
    unittest.main()
