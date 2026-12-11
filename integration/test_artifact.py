#!/usr/bin/env python3
import pathlib
import subprocess
import sys
import unittest
import zipfile

JAR = pathlib.Path(sys.argv.pop(1))
JAVA = pathlib.Path('/usr/lib/jvm/openjdk21/bin/javap')
BASE = 'io.homo.superresolution'

class Artifact(unittest.TestCase):
    def bytecode(self, name):
        return subprocess.check_output([JAVA, '-c', '-p', '-classpath', JAR, BASE + name], text=True)

    def test_d4r_registers_as_independent_upscaler(self):
        registry = self.bytecode('.common.upscale.AlgorithmDescriptions')
        self.assertIn('d4r/D4rAlgorithm.register:()V', registry, 'D4R not registered')
        self.assertIn('Field DLSS:', registry, 'D4R must not replace NVIDIA DLSS')
        provider = self.bytecode('.common.upscale.algo.d4r.D4rAlgorithm')
        self.assertIn('String d4r', provider)
        self.assertIn('D4rNative.record:', provider)
        self.assertIn('Builder.qualityPresets:', provider, 'D4R should expose bounded quality presets')

    def test_d4r_vulkan_features_are_hooked(self):
        render = self.bytecode('.core.graphics.vulkan.VkRenderSystem')
        self.assertIn('d4r/D4rDevice.apiVersion:(I)I', render, 'D4R instance API hook missing')
        self.assertIn('d4r/D4rDevice.prepare:', render, 'D4R device feature hook missing')

    def test_initial_algorithm_can_replace_absent_previous(self):
        app = self.bytecode('.common.SuperResolution')
        self.assertIn('d4r/D4rAlgorithm.destroyPrevious:', app, 'Published upstream crashes when the first previous algorithm is null')

    def test_upscaler_uses_shared_model_discovery(self):
        provider = self.bytecode('.common.upscale.algo.d4r.D4rAlgorithm')
        self.assertIn('D4rModelPaths.resolve:', provider, 'Model lookup still depends on working directory or JVM argument')

    def test_native_fsr4_registers_separately(self):
        registry = self.bytecode('.common.upscale.AlgorithmDescriptions')
        self.assertIn('fsr4up/Fsr4UpAlgorithm.register:()V', registry, 'Native FSR 4 option missing')
        self.assertIn('Field FSR4_D3D12:', registry)
        self.assertIn('d4r/D4rAlgorithm.register:()V', registry)
        self.assertIn('Fsr4UpNative.record:', self.bytecode('.common.upscale.algo.fsr4up.Fsr4UpAlgorithm'))

    def test_jar_integrity(self):
        with zipfile.ZipFile(JAR) as z:
            self.assertIsNone(z.testzip())
            self.assertIn('META-INF/neoforge.mods.toml', z.namelist())

if __name__ == '__main__':
    unittest.main()
