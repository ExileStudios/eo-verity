// A-RESUME: the application gives the units' hooks (verity_port.h) their resume service.
#pragma once

namespace verity::resume {
class Service;
}

namespace verity::port {

// nullptr (the default): every resume hook is a no-op.
void SetResumeService(resume::Service* service);

} // namespace verity::port
