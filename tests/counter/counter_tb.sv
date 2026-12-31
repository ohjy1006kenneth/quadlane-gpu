// Top level: the clock, the counter, and the start of the UVM test.
module counter_tb;

  import uvm_pkg::*;
  import counter_pkg::*;

  logic clk = 0;
  always #5 clk = ~clk;  // 100 MHz

  counter_if #(WIDTH) bus (.clk);
  logic [WIDTH-1:0] count;

  counter #(
    .WIDTH(WIDTH)
  ) dut (
    .clk,
    .rst_n (bus.rst_n),
    .enable(bus.enable),
    .count
  );

  // +BREAK flips one bit of the result. `make test` uses it to prove the test
  // notices a wrong answer.
  logic broken;
  initial broken = $test$plusargs("BREAK") != 0;
  assign bus.count = broken ? count ^ 1 : count;

  initial begin
    if ($test$plusargs("WAVES") != 0) begin
      $dumpfile("dump.fst");
      $dumpvars;
    end
    uvm_config_db#(vif_t)::set(null, "*", "vif", bus);
    run_test();
  end

endmodule
