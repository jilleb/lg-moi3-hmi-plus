import jdk.internal.org.objectweb.asm.ClassReader;
import jdk.internal.org.objectweb.asm.ClassWriter;
import jdk.internal.org.objectweb.asm.Opcodes;
import jdk.internal.org.objectweb.asm.tree.AbstractInsnNode;
import jdk.internal.org.objectweb.asm.tree.ClassNode;
import jdk.internal.org.objectweb.asm.tree.MethodInsnNode;
import jdk.internal.org.objectweb.asm.tree.MethodNode;

import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.Arrays;

/**
 * Redirects the settings panel's static calls to ToolboxSettings ("Updates &
 * information" rows) to ExtraRows and to VehicleSettings ("Vehicle preferences")
 * to VehicleRows; both have the same methods and add rows.
 * Only the owner changes; names and descriptors stay the same.
 *
 * Usage: PatchRows IN.class OUT.class [IN.class OUT.class ...]
 */
public final class PatchRows {
    private static final String[][] REDIRECTS = {
            {"moi3/performance/ToolboxSettings", "moi3/performance/ExtraRows",
                    "kinds owns information informationText label value enabled action"},
            {"moi3/performance/VehicleSettings", "moi3/performance/VehicleRows",
                    "kinds owns information showInformation label available checked toggle"}};

    public static void main(String[] args) throws Exception {
        int total = 0;
        for (int i = 0; i + 1 < args.length; i += 2) {
            ClassNode node = new ClassNode();
            new ClassReader(Files.readAllBytes(Paths.get(args[i]))).accept(node, 0);
            if (!node.name.startsWith("moi3/performance/TileSettingsPanel")) {
                throw new IllegalStateException("Unexpected class " + node.name);
            }
            int patched = 0;
            for (MethodNode method : node.methods) {
                for (AbstractInsnNode insn = method.instructions.getFirst(); insn != null; insn = insn.getNext()) {
                    if (insn instanceof MethodInsnNode) {
                        MethodInsnNode call = (MethodInsnNode) insn;
                        for (String[] redirect : REDIRECTS) {
                            if (redirect[1].equals(call.owner)) {
                                throw new IllegalStateException("Already patched: " + node.name);
                            }
                            if (call.getOpcode() == Opcodes.INVOKESTATIC && redirect[0].equals(call.owner)
                                    && Arrays.asList(redirect[2].split(" ")).contains(call.name)) {
                                call.owner = redirect[1];
                                patched++;
                                break;
                            }
                        }
                    }
                }
            }
            if (patched == 0) {
                throw new IllegalStateException("No settings call in " + node.name);
            }
            ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_MAXS);
            node.accept(writer);
            Files.write(Paths.get(args[i + 1]), writer.toByteArray());
            System.out.println("Patched " + node.name + " (" + patched + " settings calls -> ExtraRows/VehicleRows)");
            total += patched;
        }
        if (total == 0) {
            throw new IllegalStateException("Nothing patched");
        }
    }
}
